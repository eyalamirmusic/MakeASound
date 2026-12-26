#include "NoiseTail.h"

#include "Filters.h"

#include <array>
#include <cmath>

namespace IRGenerator
{
namespace
{
constexpr auto bandEdges = std::array {250.0, 750.0, 2000.0, 5000.0, 10000.0};
constexpr auto lastBand = static_cast<int>(bandEdges.size());

Samples makeNoise(double seconds, Random& random)
{
    auto noise = makeSilence(seconds);

    for (auto& sample: noise)
        sample = random.nextBipolar();

    return noise;
}

// Leaves what is above the edge in the samples.
Samples splitBelow(Samples& samples, double edge)
{
    auto below = samples;
    applyFilter(below, makeLowPass(edge));
    applyFilter(below, makeLowPass(edge));

    for (auto index = std::size_t {0}; index < samples.size(); ++index)
        samples[index] -= below[index];

    return below;
}

double getBandDecay(DecayTimes decay, int band)
{
    auto position = static_cast<double>(band) / lastBand;
    return decay.low * std::pow(decay.high / decay.low, position);
}
} // namespace

Samples makeShapedNoise(double seconds,
                        DecayTimes decay,
                        Random& random,
                        const Envelope& envelope)
{
    auto result = makeSilence(seconds);
    auto remaining = makeNoise(seconds, random);

    for (auto band = 0; band <= lastBand; ++band)
    {
        auto isLast = band == lastBand;
        auto noise = isLast ? remaining
                            : splitBelow(remaining,
                                         bandEdges[static_cast<std::size_t>(band)]);
        auto bandDecay = getBandDecay(decay, band);

        for (auto index = std::size_t {0}; index < result.size(); ++index)
        {
            auto time = static_cast<double>(index) / sampleRate;
            result[index] += noise[index] * envelope(time, bandDecay);
        }
    }

    return result;
}

} // namespace IRGenerator
