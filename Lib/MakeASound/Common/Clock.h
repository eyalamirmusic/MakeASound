#pragma once

#include <chrono>
#include <cstdint>

// Readings of std::chrono::steady_clock, counted from its own epoch: compare them
// with each other, never with wall-clock time, and never persist one.
namespace MakeASound
{
using SteadyTimePoint = std::chrono::steady_clock::time_point;

std::int64_t steadyNowUs() noexcept;
std::int64_t steadyNowMs() noexcept;
std::int64_t millisecondsSince(SteadyTimePoint start) noexcept;
} // namespace MakeASound
