#include "Response.h"

#include "Filters.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace IRGenerator
{
namespace
{
constexpr auto dcCutoff = 25.0;
constexpr auto peakDecibels = -1.0;

void fadeOut(Samples& samples, int fadeLength)
{
    auto length = static_cast<int>(samples.size());

    for (auto remaining = 0; remaining < fadeLength; ++remaining)
    {
        auto phase = std::numbers::pi * remaining / fadeLength;
        auto index = static_cast<std::size_t>(length - 1 - remaining);
        samples[index] *= 0.5 - 0.5 * std::cos(phase);
    }
}

double getPeak(const Response& response)
{
    auto peak = 0.0;

    for (auto& channel: response)
        for (auto sample: channel)
            peak = std::max(peak, std::abs(sample));

    return peak;
}
} // namespace

int toSampleCount(double seconds) noexcept
{
    return static_cast<int>(std::lround(seconds * sampleRate));
}

Samples makeSilence(double seconds)
{
    return Samples(static_cast<std::size_t>(toSampleCount(seconds)));
}

double decibelsToGain(double decibels) noexcept
{
    return std::pow(10.0, decibels / 20.0);
}

double getDecayGain(double seconds, double decaySeconds) noexcept
{
    return decibelsToGain(-60.0 * seconds / decaySeconds);
}

void finish(Response& response, double fadeSeconds)
{
    for (auto& channel: response)
    {
        applyFilter(channel, makeHighPass(dcCutoff));
        fadeOut(channel, toSampleCount(fadeSeconds));
    }

    auto gain = decibelsToGain(peakDecibels) / getPeak(response);

    for (auto& channel: response)
        for (auto& sample: channel)
            sample *= gain;
}

} // namespace IRGenerator
