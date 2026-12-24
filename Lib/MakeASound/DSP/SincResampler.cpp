#include "SincResampler.h"

#include <ESIMD/Vector.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <vector>

namespace MakeASound::DSP
{
namespace
{
using Lanes = esimd::F32;

constexpr auto tapsMultiple = 32;
constexpr auto maxExactPhases = 1024;
constexpr auto minInterpolatedPhases = 64;
constexpr auto maxInterpolatedPhases = 4096;
constexpr auto blendHeadroomDecibels = 6.0;
constexpr auto maxExactRate = 1.0e9;
constexpr std::int64_t maxFrames = std::numeric_limits<int>::max();

constexpr auto accumulatorCount = std::min(4, tapsMultiple / Lanes::lanes);
constexpr auto tapsPerStep = accumulatorCount * Lanes::lanes;

static_assert(accumulatorCount >= 2 && tapsMultiple % tapsPerStep == 0);

struct Accumulator
{
    void add(const float* samples, const float* coefficients) noexcept
    {
        for (auto i = 0; i < accumulatorCount; ++i)
        {
            auto offset = i * Lanes::lanes;
            sums[i] = sums[i].fma(Lanes::load(samples + offset),
                                  Lanes::load(coefficients + offset));
        }
    }

    float total() const noexcept
    {
        auto sum = sums[0];

        for (auto i = 1; i < accumulatorCount; ++i)
            sum = sum + sums[i];

        return sum.reduceAdd();
    }

    Lanes sums[accumulatorCount];
};

float dot(const float* samples, const float* coefficients, int taps) noexcept
{
    auto sum = Accumulator {};

    for (auto tap = 0; tap < taps; tap += tapsPerStep)
        sum.add(samples + tap, coefficients + tap);

    return sum.total();
}

float blendRows(float first, float second, float blend) noexcept
{
    return first + blend * (second - first);
}

float blendedDot(const float* samples,
                 const float* firstRow,
                 const float* secondRow,
                 float blend,
                 int taps) noexcept
{
    auto first = Accumulator {};
    auto second = Accumulator {};

    for (auto tap = 0; tap < taps; tap += tapsPerStep)
    {
        first.add(samples + tap, firstRow + tap);
        second.add(samples + tap, secondRow + tap);
    }

    return blendRows(first.total(), second.total(), blend);
}

float clippedDot(ConstChannel source, std::int64_t start, ConstChannel row) noexcept
{
    auto numTaps = static_cast<std::int64_t>(row.size());
    auto first = std::clamp<std::int64_t>(-start, 0, numTaps);
    auto last = std::clamp<std::int64_t>(source.size() - start, first, numTaps);
    auto sum = 0.f;

    for (auto tap = first; tap < last; ++tap)
        sum += source.data()[start + tap] * row.data()[tap];

    return sum;
}

double besselI0(double x) noexcept
{
    auto quarterSquare = 0.25 * x * x;
    auto term = 1.0;
    auto sum = 1.0;

    for (auto k = 1; term > sum * std::numeric_limits<double>::epsilon(); ++k)
    {
        term *= quarterSquare / (static_cast<double>(k) * k);
        sum += term;
    }

    return sum;
}

double kaiserBeta(double stopbandDecibels) noexcept
{
    if (stopbandDecibels > 50.0)
        return 0.1102 * (stopbandDecibels - 8.7);

    if (stopbandDecibels >= 21.0)
        return 0.5842 * std::pow(stopbandDecibels - 21.0, 0.4)
               + 0.07886 * (stopbandDecibels - 21.0);

    return 0.0;
}

double sinc(double x) noexcept
{
    if (std::abs(x) < 1.0e-9)
        return 1.0;

    auto angle = std::numbers::pi * x;
    return std::sin(angle) / angle;
}

// Times and frequencies are in source samples and cycles per source sample.
struct Kernel
{
    Kernel(double cutoffToUse, double stopbandDecibels, int tapsToUse) noexcept
        : cutoff(cutoffToUse)
        , beta(kaiserBeta(stopbandDecibels))
        , windowScale(1.0 / besselI0(beta))
        , taps(tapsToUse)
        , halfWidth(tapsToUse / 2)
    {
    }

    double at(double time) const noexcept
    {
        auto windowPosition = time / halfWidth;
        auto remaining = 1.0 - windowPosition * windowPosition;

        if (remaining < 0.0)
            return 0.0;

        return 2.0 * cutoff * sinc(2.0 * cutoff * time)
               * besselI0(beta * std::sqrt(remaining)) * windowScale;
    }

    double atTap(int tap, double fraction) const noexcept
    {
        return at(fraction + halfWidth - 1 - tap);
    }

    void fillRow(Channel row, double fraction, double* unscaled) const noexcept
    {
        auto sum = 0.0;

        for (auto tap = 0; tap < taps; ++tap)
        {
            unscaled[tap] = atTap(tap, fraction);
            sum += unscaled[tap];
        }

        for (auto tap = 0; tap < taps; ++tap)
            row[tap] = static_cast<float>(unscaled[tap] / sum);
    }

    double cutoff;
    double beta;
    double windowScale;
    int taps;
    int halfWidth;
};

struct Ratio
{
    std::int64_t target = 0;
    std::int64_t source = 0;
};

bool isExactRate(double rate) noexcept
{
    return rate >= 1.0 && rate <= maxExactRate && rate == std::floor(rate);
}

// Zero to zero when either rate is not integral.
Ratio reducedRatio(double sourceRate, double targetRate) noexcept
{
    if (!isExactRate(sourceRate) || !isExactRate(targetRate))
        return {};

    auto source = static_cast<std::int64_t>(sourceRate);
    auto target = static_cast<std::int64_t>(targetRate);
    auto divisor = std::gcd(source, target);

    return {target / divisor, source / divisor};
}

int interpolatedPhaseCount(double cutoff, double stopbandDecibels) noexcept
{
    auto allowedError =
        std::pow(10.0, -(stopbandDecibels + blendHeadroomDecibels) / 20.0);
    auto needed =
        std::ceil(2.0 * std::numbers::pi * cutoff / std::sqrt(8.0 * allowedError));

    auto clamped = std::clamp(needed,
                              static_cast<double>(minInterpolatedPhases),
                              static_cast<double>(maxInterpolatedPhases));

    return static_cast<int>(std::bit_ceil(static_cast<unsigned>(clamped)));
}

int tapCount(const SincQuality& quality, double scale) noexcept
{
    auto zeroCrossings = std::max(1, quality.zeroCrossings);
    auto multiples = std::ceil(2.0 * zeroCrossings / scale / tapsMultiple);
    return static_cast<int>(multiples) * tapsMultiple;
}
} // namespace

SincResampler::SincResampler(double sourceRateToUse,
                             double targetRateToUse,
                             const SincQuality& quality)
{
    if (!(sourceRateToUse > 0.0 && targetRateToUse > 0.0))
        return;

    sourceRate = sourceRateToUse;
    targetRate = targetRateToUse;

    if (sourceRate == targetRate)
        return;

    auto scale = std::min(1.0, targetRate / sourceRate);
    auto stopbandDecibels = std::max(8.0, quality.stopbandDecibels);

    numTaps = tapCount(quality, scale);

    auto stopbandEdge = 0.5 * scale;
    auto transition =
        std::min(stopbandEdge, (stopbandDecibels - 7.95) / (14.357 * numTaps));

    choosePhases(stopbandEdge - 0.5 * transition, stopbandDecibels);
}

void SincResampler::choosePhases(double cutoff, double stopbandDecibels)
{
    auto reduced = reducedRatio(sourceRate, targetRate);
    exactPhases = reduced.target > 0 && reduced.target <= maxExactPhases;

    if (exactPhases)
    {
        numPhases = static_cast<int>(reduced.target);
        phaseStep = static_cast<int>(reduced.source);
    }
    else
    {
        numPhases = interpolatedPhaseCount(cutoff, stopbandDecibels);
    }

    phaseRows.setSize(exactPhases ? numPhases : numPhases + 1, numTaps);

    auto kernel = Kernel {cutoff, stopbandDecibels, numTaps};
    auto unscaledRow = std::vector<double>(static_cast<std::size_t>(numTaps));

    for (auto row = 0; row < phaseRows.getNumChannels(); ++row)
        kernel.fillRow(phaseRows[row],
                       static_cast<double>(row) / numPhases,
                       unscaledRow.data());
}

double
    SincResampler::getInterpolatedPosition(std::int64_t outputFrame) const noexcept
{
    return static_cast<double>(outputFrame) * sourceRate / targetRate;
}

std::int64_t SincResampler::countExactFrames(int numSourceFrames) const noexcept
{
    auto endInPhases = static_cast<std::int64_t>(numSourceFrames) * numPhases;
    return (endInPhases + phaseStep - 1) / phaseStep;
}

std::int64_t
    SincResampler::countInterpolatedFrames(int numSourceFrames) const noexcept
{
    auto estimate = std::ceil(numSourceFrames * targetRate / sourceRate);
    auto count = static_cast<std::int64_t>(
        std::min(estimate, static_cast<double>(maxFrames)));

    while (count > 0 && getInterpolatedPosition(count - 1) >= numSourceFrames)
        --count;

    while (count < maxFrames && getInterpolatedPosition(count) < numSourceFrames)
        ++count;

    return count;
}

int SincResampler::getNumOutputFrames(int numSourceFrames) const noexcept
{
    if (!hasValidRates() || numSourceFrames <= 0)
        return 0;

    if (sourceRate == targetRate)
        return numSourceFrames;

    auto count = exactPhases ? countExactFrames(numSourceFrames)
                             : countInterpolatedFrames(numSourceFrames);

    return static_cast<int>(std::min(count, maxFrames));
}

SincResampler::SourcePosition
    SincResampler::getSourcePosition(int outputFrame) const noexcept
{
    if (exactPhases)
    {
        auto inPhases = static_cast<std::int64_t>(outputFrame) * phaseStep;
        return {inPhases / numPhases, static_cast<int>(inPhases % numPhases)};
    }

    auto position = getInterpolatedPosition(outputFrame);
    auto frame = static_cast<std::int64_t>(position);
    auto tablePosition = (position - static_cast<double>(frame)) * numPhases;
    auto row = static_cast<int>(tablePosition);

    return {frame, row, static_cast<float>(tablePosition - row)};
}

float SincResampler::filterInside(const float* window,
                                  const SourcePosition& position) const noexcept
{
    const auto* row = phaseRows.getChannelPointer(position.row);

    if (exactPhases)
        return dot(window, row, numTaps);

    const auto* nextRow = phaseRows.getChannelPointer(position.row + 1);
    return blendedDot(window, row, nextRow, position.blend, numTaps);
}

float SincResampler::filterAcrossEdge(ConstChannel source,
                                      std::int64_t start,
                                      const SourcePosition& position) const noexcept
{
    auto value = clippedDot(source, start, phaseRows[position.row]);

    if (exactPhases)
        return value;

    auto nextValue = clippedDot(source, start, phaseRows[position.row + 1]);
    return blendRows(value, nextValue, position.blend);
}

float SincResampler::filter(ConstChannel source,
                            const SourcePosition& position) const noexcept
{
    auto start = position.frame - (numTaps / 2 - 1);

    if (start >= 0 && start + numTaps <= source.size())
        return filterInside(source.data() + start, position);

    return filterAcrossEdge(source, start, position);
}

void SincResampler::resample(const Buffer& source, Buffer& target) const noexcept
{
    if (!hasValidRates() || sourceRate == targetRate)
    {
        target.clear();

        if (hasValidRates())
            target.copyFrom(source);

        return;
    }

    auto sharedChannels = std::min(source.getNumChannels(), target.getNumChannels());

    for (auto channel = 0; channel < sharedChannels; ++channel)
    {
        auto input = source[channel];
        auto output = target[channel];

        for (auto frame = 0; frame < target.getNumSamples(); ++frame)
            output[frame] = filter(input, getSourcePosition(frame));
    }

    for (auto channel = sharedChannels; channel < target.getNumChannels(); ++channel)
        target[channel].fill(0.f);
}

Buffer resample(const Buffer& source,
                double sourceRate,
                double targetRate,
                const SincQuality& quality)
{
    if (source.isEmpty())
        return {source.getNumChannels(), 0};

    auto resampler = SincResampler {sourceRate, targetRate, quality};
    auto numFrames = resampler.getNumOutputFrames(source.getNumSamples());
    auto target = Buffer {source.getNumChannels(), numFrames};

    resampler.resample(source, target);
    return target;
}

} // namespace MakeASound::DSP
