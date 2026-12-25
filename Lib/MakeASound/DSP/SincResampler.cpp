#include "SincResampler.h"

#include "SincKernel/SincKernel.h"

#include <ESIMD/KernelTiers.h>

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
constexpr auto maxExactPhases = 1024;
constexpr auto minInterpolatedPhases = 64;
constexpr auto maxInterpolatedPhases = 4096;
constexpr auto blendHeadroomDecibels = 6.0;
constexpr auto maxExactRate = 1.0e9;
constexpr std::int64_t maxFrames = std::numeric_limits<int>::max();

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
    auto multiples =
        std::ceil(2.0 * zeroCrossings / scale / Detail::sincTapsMultiple);
    return static_cast<int>(multiples) * Detail::sincTapsMultiple;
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
    return Detail::getInterpolatedSincPosition(
        static_cast<double>(outputFrame), sourceRate, targetRate);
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

void SincResampler::resample(const Buffer& source, Buffer& target) const noexcept
{
    if (!hasValidRates() || sourceRate == targetRate)
    {
        target.clear();

        if (hasValidRates())
            target.copyFrom(source);

        return;
    }

    const auto& kernel = esimd::widestKernel<Detail::SincKernel>();
    auto table = Detail::SincTable {.rows = phaseRows.getChannelPointers(),
                                    .numTaps = numTaps,
                                    .numPhases = numPhases,
                                    .exactPhases = exactPhases,
                                    .phaseStep = phaseStep,
                                    .sourceRate = sourceRate,
                                    .targetRate = targetRate};

    auto sharedChannels = std::min(source.getNumChannels(), target.getNumChannels());

    for (auto channel = 0; channel < sharedChannels; ++channel)
        kernel.resample(table,
                        source.getChannelPointer(channel),
                        source.getNumSamples(),
                        target.getChannelPointer(channel),
                        target.getNumSamples());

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
