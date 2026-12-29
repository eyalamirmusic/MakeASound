#pragma once

#include <chrono>
#include <cstdint>

// From an arbitrary epoch: compare readings only with each other; never persist.
namespace MakeASound
{
using SteadyTimePoint = std::chrono::steady_clock::time_point;

std::int64_t steadyNowUs() noexcept;
std::int64_t steadyNowMs() noexcept;
std::int64_t millisecondsSince(SteadyTimePoint start) noexcept;
} // namespace MakeASound
