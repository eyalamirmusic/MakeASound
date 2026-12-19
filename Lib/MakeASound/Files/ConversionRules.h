#pragma once

#include <cmath>
#include <cstdint>
#include <limits>

namespace MakeASound::Files::Detail
{
constexpr auto int32FullScale = 2147483647.0;
constexpr auto int32Range = 2147483648.0;

inline std::int32_t toFullScale(double sample) noexcept
{
    if (std::isnan(sample))
        return 0;

    if (sample <= -1.0)
        return std::numeric_limits<std::int32_t>::min();

    if (sample >= 1.0)
        return std::numeric_limits<std::int32_t>::max();

    auto product = int32FullScale * sample;
    return (std::int32_t) std::nearbyint(product);
}

inline float fromFullScale(std::int32_t sample) noexcept
{
    return (float) ((double) sample / int32Range);
}
} // namespace MakeASound::Files::Detail
