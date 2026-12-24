#pragma once

#include <algorithm>
#include <cstdint>

namespace MakeASound
{

// Due once events pause, or once a burst has gone on for the longest wait. Times
// are microseconds of one clock.
class BurstTimer
{
public:
    static constexpr auto quietTimeUs = std::int64_t {100000};
    static constexpr auto longestWaitUs = std::int64_t {1000000};

    void add(std::int64_t nowUs) noexcept
    {
        if (!pending)
            firstUs = nowUs;

        lastUs = nowUs;
        pending = true;
    }

    void clear() noexcept { pending = false; }

    bool isPending() const noexcept { return pending; }

    std::int64_t getDueTime() const noexcept
    {
        return std::min(lastUs + quietTimeUs, firstUs + longestWaitUs);
    }

    bool isDue(std::int64_t nowUs) const noexcept
    {
        return pending && nowUs >= getDueTime();
    }

private:
    std::int64_t firstUs = 0;
    std::int64_t lastUs = 0;
    bool pending = false;
};

} // namespace MakeASound
