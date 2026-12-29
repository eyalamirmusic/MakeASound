#include "WorkerExit.h"

namespace MakeASound::Hosting
{

// POSIX: eacp's Process reports WIFSIGNALED as 128 + WTERMSIG.
WorkerExit classifyWorkerExit(int exitCode) noexcept
{
    constexpr auto signalBase = 128;
    constexpr auto highestSignal = 64;

    if (exitCode > signalBase && exitCode <= signalBase + highestSignal)
        return {WorkerEnd::crashed, exitCode - signalBase};

    return {WorkerEnd::exited, 0};
}

} // namespace MakeASound::Hosting
