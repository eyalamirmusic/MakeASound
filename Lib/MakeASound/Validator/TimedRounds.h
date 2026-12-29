#pragma once

#include <chrono>
#include <functional>

namespace MakeASound::Validator
{

// How long a test's repeated work runs: for `budget` of wall-clock time, with a
// `pause` between rounds, but never fewer than `minRounds`. A budget rather than
// a count of pauses, since a sleep's length is the system's: a 10 ms sleep on
// the macOS CI runners takes 35 to 40 ms, so a count made the same test four
// times longer there than on Windows.
struct TimedRounds
{
    std::chrono::milliseconds budget {0};
    std::chrono::milliseconds pause {10};
    int minRounds = 0;
};

// Runs `round`, then sleeps `rounds.pause`, until at least `rounds.minRounds`
// have run and `rounds.budget` has passed since the first began (a round that
// ends the run sleeps no pause after it), or until `stop()`, checked before
// every round. Time is steady_clock's. Returns the number of rounds run.
int runTimedRounds(const TimedRounds& rounds,
                   const std::function<bool()>& stop,
                   const std::function<void()>& round);

// Sleeps until `duration` has passed on steady_clock, in slices of at most
// `slice`, stopping early once `stop()`, checked before every slice.
void sleepFor(std::chrono::milliseconds duration,
              const std::function<bool()>& stop,
              std::chrono::milliseconds slice = std::chrono::milliseconds(10));

} // namespace MakeASound::Validator
