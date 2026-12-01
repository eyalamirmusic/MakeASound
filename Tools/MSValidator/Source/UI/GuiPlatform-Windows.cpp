#include "GuiPlatform.h"

#include <windows.h>

namespace MakeASound::MSValidator::UI
{

std::string whyNoWindow()
{
    auto session = DWORD {0};

    if (ProcessIdToSessionId(GetCurrentProcessId(), &session) && session == 0)
        return "this process runs in session 0 (a service, or the stock sshd), "
               "which has no desktop to show a window on";

    return {};
}

// A console listing this process alone was made for it: Explorer or a shortcut
// started a console-subsystem binary. One a terminal shares lists the
// terminal's processes too.
void releaseOwnConsole()
{
    DWORD processes[2] = {};

    if (GetConsoleProcessList(processes, 2) == 1)
        FreeConsole();
}

} // namespace MakeASound::MSValidator::UI
