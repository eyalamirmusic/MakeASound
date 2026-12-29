#include "TimedRounds.h"

#include <algorithm>
#include <thread>

namespace MakeASound::Validator
{

int runTimedRounds(const TimedRounds& rounds,
                   const std::function<bool()>& stop,
                   const std::function<void()>& round)
{
    using Clock = std::chrono::steady_clock;

    const auto start = Clock::now();
    auto count = 0;

    while (!stop())
    {
        round();
        ++count;

        if (count >= rounds.minRounds && Clock::now() - start >= rounds.budget)
            break;

        std::this_thread::sleep_for(rounds.pause);
    }

    return count;
}

void sleepFor(std::chrono::milliseconds duration,
              const std::function<bool()>& stop,
              std::chrono::milliseconds slice)
{
    using Clock = std::chrono::steady_clock;

    const auto end = Clock::now() + duration;

    while (!stop())
    {
        const auto now = Clock::now();

        if (now >= end)
            return;

        std::this_thread::sleep_for(std::min<Clock::duration>(slice, end - now));
    }
}

} // namespace MakeASound::Validator
