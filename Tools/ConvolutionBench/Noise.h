#pragma once

#include <cmath>
#include <random>
#include <vector>

namespace ConvolutionBench
{

// White, in [-1, 1), the same on every platform.
inline std::vector<float> makeNoise(int numSamples, unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto noise = std::vector<float>(static_cast<std::size_t>(numSamples));

    for (auto& sample: noise)
        sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return noise;
}

// Falls by 60 dB over its length, with unit energy.
inline std::vector<float> makeDecayingNoise(int numSamples, unsigned seed)
{
    constexpr auto sixtyDecibels = 6.907755278982137;

    auto response = makeNoise(numSamples, seed);
    auto energy = 0.0;

    for (auto index = std::size_t {0}; index < response.size(); ++index)
    {
        auto position = static_cast<double>(index) / numSamples;
        response[index] *= static_cast<float>(std::exp(-sixtyDecibels * position));
        energy += response[index] * response[index];
    }

    for (auto& sample: response)
        sample /= static_cast<float>(std::sqrt(energy));

    return response;
}

} // namespace ConvolutionBench
