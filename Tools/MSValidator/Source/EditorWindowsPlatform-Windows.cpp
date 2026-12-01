#include "EditorWindows.h"
#include "EditorWindowsPlatform.h"

#include <windows.h>

namespace MakeASound::MSValidator
{

// Session 0 (a service, or a command run through the stock sshd) has no desktop
// compositor: a window there cannot show, and an editor that composites fails
// or waits. A logged-in user's session, locked or disconnected, is fine.
std::string whyNoEditorWindows()
{
    auto session = DWORD {0};

    if (ProcessIdToSessionId(GetCurrentProcessId(), &session) && session == 0)
        return "this process runs in session 0 (a service, or the stock sshd), "
               "which has no desktop to show an editor on";

    return {};
}

void chooseWindowSystem() {}

} // namespace MakeASound::MSValidator
