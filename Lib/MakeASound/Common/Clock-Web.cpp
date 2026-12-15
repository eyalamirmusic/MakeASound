#include "Clock.h"

#include <emscripten/emscripten.h>

// emscripten_get_now(), since std::chrono::steady_clock (CLOCK_MONOTONIC) fails in
// an AudioWorklet's scope, which has no performance.now(): there it falls back to
// Date.now(), in milliseconds, on the same epoch the page's -pthread reading has.
namespace MakeASound
{
std::int64_t steadyNowUs() noexcept
{
    return static_cast<std::int64_t>(emscripten_get_now() * 1000.0);
}

std::int64_t steadyNowMs() noexcept
{
    return static_cast<std::int64_t>(emscripten_get_now());
}

std::int64_t millisecondsSince(SteadyTimePoint start) noexcept
{
    const auto elapsed = std::chrono::steady_clock::now() - start;
    return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
}
} // namespace MakeASound
