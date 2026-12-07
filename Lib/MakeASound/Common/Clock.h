#pragma once

#include <chrono>
#include <cstdint>

// Readings of std::chrono::steady_clock, counted from its own epoch: compare them
// with each other, never with wall-clock time, and never persist one.
namespace MakeASound
{
using SteadyTimePoint = std::chrono::steady_clock::time_point;

inline std::int64_t steadyNowUs() noexcept
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

inline std::int64_t steadyNowMs() noexcept
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

inline std::int64_t millisecondsSince(SteadyTimePoint start) noexcept
{
    const auto elapsed = std::chrono::steady_clock::now() - start;
    return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
}
} // namespace MakeASound
