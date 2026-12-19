#pragma once

#include <cstdint>

namespace MakeASound::Files
{
// Clamped to [-1, 1] first; a NaN gives 0.
std::int32_t floatToInt32(float sample) noexcept;
std::int32_t floatToInt32(double sample) noexcept;

// Exact for every 8-, 16- and 24-bit sample.
float int32ToFloat(std::int32_t sample) noexcept;
} // namespace MakeASound::Files
