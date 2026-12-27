#pragma once

#include <cstdint>

namespace MakeASound
{

// Internal: whether a block of numSamples arrived a whole period late. No previous
// callback (0) is not a dropout.
inline bool isDropout(std::int64_t previousUs,
                      std::int64_t arrivedUs,
                      int numSamples,
                      int sampleRate) noexcept
{
    constexpr auto marginUs = std::int64_t {1000};

    if (previousUs <= 0 || sampleRate <= 0 || numSamples <= 0)
        return false;

    auto periodUs = numSamples * std::int64_t {1000000} / sampleRate;

    return arrivedUs - previousUs > periodUs * 2 + marginUs;
}

} // namespace MakeASound
