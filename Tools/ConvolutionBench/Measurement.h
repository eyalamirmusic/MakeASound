#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <vector>

namespace ConvolutionBench
{

using Clock = std::chrono::steady_clock;

inline double getNanosecondsSince(Clock::time_point start) noexcept
{
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}

// Keeps the compiler from discarding the work that produced the value.
void consume(float value) noexcept;

struct Timing
{
    explicit Timing(std::vector<double> samples);

    double median = 0.0;
    double minimum = 0.0;
};

using Pass = std::function<void()>;

// Nanoseconds per pass.
Timing measure(const Pass& pass);

// Nanoseconds per pass, one for each. All take turns, and turns at going first.
std::vector<Timing> measureInTurns(const std::vector<Pass>& passes);

} // namespace ConvolutionBench
