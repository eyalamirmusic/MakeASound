#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace MakeASound::Files::Detail
{
constexpr std::uint32_t aifcVersion1 = 0xA2805140u;

constexpr auto extendedExponentBias = 16383;
constexpr auto extendedInfinityExponent = 0x7fffu;

// The 80-bit big-endian extended number a COMM chunk stores the rate as.
inline std::array<std::uint8_t, 10> doubleToExtended(double value) noexcept
{
    auto out = std::array<std::uint8_t, 10> {};
    auto sign = std::signbit(value) ? 0x8000u : 0u;
    auto magnitude = std::fabs(value);
    auto signAndExponent = sign;
    auto mantissa = std::uint64_t {0};

    if (!std::isfinite(magnitude))
    {
        signAndExponent = sign | extendedInfinityExponent;
    }
    else if (magnitude != 0.0)
    {
        auto exponent = 0;
        auto fraction = std::frexp(magnitude, &exponent);
        mantissa = (std::uint64_t) std::ldexp(fraction, 64);
        signAndExponent =
            sign | (std::uint32_t) (exponent - 1 + extendedExponentBias);
    }

    out[0] = (std::uint8_t) (signAndExponent >> 8);
    out[1] = (std::uint8_t) signAndExponent;

    for (auto i = 0; i < 8; ++i)
        out[(std::size_t) (2 + i)] = (std::uint8_t) (mantissa >> (56 - 8 * i));

    return out;
}
} // namespace MakeASound::Files::Detail
