#pragma once

// Internal: AIFF constants and the 80-bit sample-rate encoding AiffWriter uses
// (AiffReader decodes it).

#include <array>
#include <cmath>
#include <cstdint>

namespace MakeASound::Files::Detail
{
// The AIFF-C version 1 timestamp an 'FVER' chunk holds.
constexpr std::uint32_t aifcVersion1 = 0xA2805140u;

// A double as the IEEE 754 80-bit extended number of a COMM chunk, big-endian:
// sign, 15-bit exponent (bias 16383), 64-bit mantissa with an explicit integer
// bit. Exact for every finite double (the mantissa has room for its 53 bits and
// the exponent for its range); 0 for zero, and the infinity pattern for
// infinities and NaNs, which no rate can be.
inline std::array<std::uint8_t, 10> doubleToExtended(double value) noexcept
{
    auto out = std::array<std::uint8_t, 10> {};
    auto sign = std::signbit(value) ? 0x8000u : 0u;
    auto magnitude = std::fabs(value);
    auto signAndExponent = sign;
    auto mantissa = std::uint64_t {0};

    if (!std::isfinite(magnitude))
    {
        signAndExponent = sign | 0x7fffu;
    }
    else if (magnitude != 0.0)
    {
        // magnitude = fraction * 2^exponent with fraction in [0.5, 1): the
        // mantissa is fraction * 2^64, its top bit the integer bit, and the
        // number (mantissa / 2^63) * 2^(exponent - 1).
        auto exponent = 0;
        auto fraction = std::frexp(magnitude, &exponent);
        mantissa = (std::uint64_t) std::ldexp(fraction, 64);
        signAndExponent = sign | (std::uint32_t) (exponent - 1 + 16383);
    }

    out[0] = (std::uint8_t) (signAndExponent >> 8);
    out[1] = (std::uint8_t) signAndExponent;

    for (auto i = 0; i < 8; ++i)
        out[(std::size_t) (2 + i)] = (std::uint8_t) (mantissa >> (56 - 8 * i));

    return out;
}
} // namespace MakeASound::Files::Detail
