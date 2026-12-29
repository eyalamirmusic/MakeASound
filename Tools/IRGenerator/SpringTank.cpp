#include "SpringTank.h"

#include "Filters.h"

#include <array>
#include <utility>

namespace IRGenerator
{
namespace
{
constexpr auto seconds = 1.2;
constexpr auto decaySeconds = 0.8;

// With this stretch a spring's delay rises with frequency up to 4.8 kHz.
constexpr auto allPassStretch = 5;
constexpr auto allPassCoefficient = 0.6;
constexpr auto allPassesPerTrip = 70;

void applyStretchedAllPass(Samples& samples)
{
    auto past = std::array<double, allPassStretch> {};
    auto slot = std::size_t {0};

    for (auto& sample: samples)
    {
        auto delayed = past[slot];
        auto fed = sample - allPassCoefficient * delayed;
        past[slot] = fed;
        sample = allPassCoefficient * fed + delayed;
        slot = (slot + 1) % past.size();
    }
}

void delay(Samples& samples, int delaySamples)
{
    samples.insert(samples.begin(), static_cast<std::size_t>(delaySamples), 0.0);
    samples.resize(samples.size() - static_cast<std::size_t>(delaySamples));
}

void addSpring(Samples& output, double tripSeconds)
{
    auto wave = makeSilence(seconds);
    wave.front() = 1.0;

    for (auto time = tripSeconds; time < seconds; time += tripSeconds)
    {
        for (auto pass = 0; pass < allPassesPerTrip; ++pass)
            applyStretchedAllPass(wave);

        delay(wave, toSampleCount(tripSeconds));

        for (auto& sample: wave)
            sample *= -getDecayGain(tripSeconds, decaySeconds);

        for (auto index = std::size_t {0}; index < output.size(); ++index)
            output[index] += wave[index];
    }
}
} // namespace

Response makeSpringTank()
{
    constexpr auto fadeSeconds = 0.2;
    constexpr auto lowestFrequency = 110.0;
    constexpr auto highestFrequency = 3800.0;

    auto response = Response {};

    for (auto& trips: {std::array {0.033, 0.0412}, std::array {0.0361, 0.0447}})
    {
        auto samples = makeSilence(seconds);

        for (auto tripSeconds: trips)
            addSpring(samples, tripSeconds);

        applyFilter(samples, makeLowPass(highestFrequency));
        applyFilter(samples, makeLowPass(highestFrequency));
        applyFilter(samples, makeHighPass(lowestFrequency));
        response.push_back(std::move(samples));
    }

    finish(response, fadeSeconds);
    return response;
}

} // namespace IRGenerator
