// See "The resampler's vector kernel" in Docs/Invariants.md.

#include "SincKernel.h"

#include <ESIMD/KernelTiers.h>
#include <ESIMD/Vector.h>

#include <cstdint>

namespace MakeASound::DSP::Detail
{
namespace
{
using SincLanes = esimd::F32;

constexpr auto sincVectorsPerMultiple = sincTapsMultiple / SincLanes::lanes;
constexpr auto sincAccumulatorCount =
    sincVectorsPerMultiple < 4 ? sincVectorsPerMultiple : 4;
constexpr auto sincTapsPerStep = sincAccumulatorCount * SincLanes::lanes;

static_assert(sincAccumulatorCount >= 2 && sincTapsMultiple % sincTapsPerStep == 0);

struct SincAccumulator
{
    void add(const float* samples, const float* coefficients) noexcept
    {
        for (auto i = 0; i < sincAccumulatorCount; ++i)
        {
            auto offset = i * SincLanes::lanes;
            sums[i] = sums[i].fma(SincLanes::load(samples + offset),
                                  SincLanes::load(coefficients + offset));
        }
    }

    float total() const noexcept
    {
        auto sum = sums[0];

        for (auto i = 1; i < sincAccumulatorCount; ++i)
            sum = sum + sums[i];

        return sum.reduceAdd();
    }

    SincLanes sums[sincAccumulatorCount];
};

struct SincSource
{
    bool holds(std::int64_t start, int numTaps) const noexcept
    {
        return start >= 0 && start + numTaps <= numFrames;
    }

    const float* samples;
    std::int64_t numFrames;
};

float getFirstSincLane(const SincLanes& lanes) noexcept
{
    float values[SincLanes::lanes];
    SincLanes::store(values, lanes);
    return values[0];
}

float blendSincRows(float first, float second, float blend) noexcept
{
    auto sum = SincLanes::broadcast(first).fma(SincLanes::broadcast(blend),
                                               SincLanes::broadcast(second - first));
    return getFirstSincLane(sum);
}

float sumSincTaps(const float* samples, const float* row, int numTaps) noexcept
{
    auto sum = SincAccumulator {};

    for (auto tap = 0; tap < numTaps; tap += sincTapsPerStep)
        sum.add(samples + tap, row + tap);

    return sum.total();
}

float sumBlendedSincTaps(const float* samples,
                         const float* firstRow,
                         const float* secondRow,
                         float blend,
                         int numTaps) noexcept
{
    auto first = SincAccumulator {};
    auto second = SincAccumulator {};

    for (auto tap = 0; tap < numTaps; tap += sincTapsPerStep)
    {
        first.add(samples + tap, firstRow + tap);
        second.add(samples + tap, secondRow + tap);
    }

    return blendSincRows(first.total(), second.total(), blend);
}

float sumClippedSincTaps(const SincSource& source,
                         std::int64_t start,
                         const float* row,
                         int numTaps) noexcept
{
    auto framesLeft = source.numFrames - start;
    auto first = start < 0 ? -start : 0;
    auto last = framesLeft < numTaps ? framesLeft : numTaps;
    auto sum = SincLanes::zero();

    for (auto tap = first; tap < last; ++tap)
        sum = sum.fma(SincLanes::loadBroadcast(source.samples + (start + tap)),
                      SincLanes::loadBroadcast(row + tap));

    return getFirstSincLane(sum);
}

void resampleAtExactSincPhases(const SincTable& table,
                               const SincSource& source,
                               float* target,
                               int numTargetFrames) noexcept
{
    auto numTaps = table.numTaps;
    auto startStep = table.phaseStep / table.numPhases;
    auto phaseStep = table.phaseStep % table.numPhases;
    auto start = static_cast<std::int64_t>(1 - numTaps / 2);
    auto phase = 0;

    for (auto frame = 0; frame < numTargetFrames; ++frame)
    {
        const auto* row = table.rows[phase];

        target[frame] = source.holds(start, numTaps)
                            ? sumSincTaps(source.samples + start, row, numTaps)
                            : sumClippedSincTaps(source, start, row, numTaps);

        start += startStep;
        phase += phaseStep;

        if (phase >= table.numPhases)
        {
            phase -= table.numPhases;
            ++start;
        }
    }
}

void resampleAtInterpolatedSincPhases(const SincTable& table,
                                      const SincSource& source,
                                      float* target,
                                      int numTargetFrames) noexcept
{
    auto numTaps = table.numTaps;

    for (auto frame = 0; frame < numTargetFrames; ++frame)
    {
        auto position = getInterpolatedSincPosition(
            static_cast<double>(frame), table.sourceRate, table.targetRate);
        auto sourceFrame = static_cast<std::int64_t>(position);
        auto phasePosition =
            (position - static_cast<double>(sourceFrame)) * table.numPhases;
        auto phase = static_cast<int>(phasePosition);
        auto blend = static_cast<float>(phasePosition - phase);

        auto start = sourceFrame + 1 - numTaps / 2;
        const auto* row = table.rows[phase];
        const auto* nextRow = table.rows[phase + 1];

        target[frame] =
            source.holds(start, numTaps)
                ? sumBlendedSincTaps(
                      source.samples + start, row, nextRow, blend, numTaps)
                : blendSincRows(sumClippedSincTaps(source, start, row, numTaps),
                                sumClippedSincTaps(source, start, nextRow, numTaps),
                                blend);
    }
}

void resampleSincChannel(const SincTable& table,
                         const float* source,
                         int numSourceFrames,
                         float* target,
                         int numTargetFrames) noexcept
{
    auto wave = SincSource {source, numSourceFrames};

    if (table.exactPhases)
        resampleAtExactSincPhases(table, wave, target, numTargetFrames);
    else
        resampleAtInterpolatedSincPhases(table, wave, target, numTargetFrames);
}
} // namespace

} // namespace MakeASound::DSP::Detail

namespace esimd
{

MakeASound::DSP::Detail::SincKernel
    exportKernel(KernelFor<MakeASound::DSP::Detail::SincKernel, ThisTier>) noexcept
{
    return {.resample = MakeASound::DSP::Detail::resampleSincChannel};
}

} // namespace esimd
