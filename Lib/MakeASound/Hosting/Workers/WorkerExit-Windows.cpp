#include "WorkerExit.h"

#include <cstdint>

namespace MakeASound::Hosting
{

// Windows: eacp's Process reports GetExitCodeProcess's DWORD as an int, so an
// unhandled exception's NTSTATUS arrives negative. Its top two bits are the
// severity, and 11 is an error.
WorkerExit classifyWorkerExit(int exitCode) noexcept
{
    const auto status = static_cast<std::uint32_t>(exitCode);

    if ((status & 0xC0000000u) == 0xC0000000u)
        return {WorkerEnd::crashed, 0};

    return {WorkerEnd::exited, 0};
}

} // namespace MakeASound::Hosting
