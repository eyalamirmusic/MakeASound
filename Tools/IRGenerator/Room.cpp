#include "Room.h"

#include "Filters.h"

#include <cmath>
#include <numbers>
#include <utility>

namespace IRGenerator
{
namespace
{
constexpr auto fadeProportion = 0.15;

double getBuildUpGain(double seconds, double buildUpSeconds)
{
    if (seconds >= buildUpSeconds)
        return 1.0;

    return 0.5 - 0.5 * std::cos(std::numbers::pi * seconds / buildUpSeconds);
}

Samples makeTail(const RoomSettings& settings, Random& random)
{
    auto envelope = [&](double time, double decaySeconds)
    {
        auto elapsed = time - settings.preDelaySeconds;

        if (elapsed < 0.0)
            return 0.0;

        return getBuildUpGain(elapsed, settings.buildUpSeconds)
               * getDecayGain(elapsed, decaySeconds);
    };

    return makeShapedNoise(settings.seconds, settings.decay, random, envelope);
}

void addReflections(Samples& samples, const RoomSettings& settings, Random& random)
{
    constexpr auto spacingJitter = 0.4;
    constexpr auto lastReflectionDecibels = -12.0;

    auto& reflections = settings.reflections;

    for (auto index = 0; index < reflections.count; ++index)
    {
        auto jitter = index == 0 ? 0.0 : spacingJitter * random.nextBipolar();
        auto position = (index + jitter) / reflections.count;
        auto time = settings.preDelaySeconds + position * reflections.spanSeconds;
        auto level = reflections.gain * (1.0 + 0.3 * random.nextBipolar());

        samples[static_cast<std::size_t>(toSampleCount(time))] +=
            random.nextSign() * level
            * decibelsToGain(lastReflectionDecibels * position);
    }
}
} // namespace

Response makeRoom(const RoomSettings& settings)
{
    auto random = Random {settings.seed};
    auto response = Response {};

    for (auto channel = 0; channel < settings.numChannels; ++channel)
    {
        auto samples = makeTail(settings, random);
        addReflections(samples, settings, random);
        applyFilter(samples, makeLowPass(settings.highestFrequency));
        applyFilter(samples, makeHighPass(settings.lowestFrequency));
        response.push_back(std::move(samples));
    }

    finish(response, fadeProportion * settings.seconds);
    return response;
}

} // namespace IRGenerator
