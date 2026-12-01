#include "GuiPlatform.h"

#include <eacp/Core/Utils/Environment.h>

namespace MakeASound::MSValidator::UI
{

// Without a display eacp makes a headless window, which nobody would see, and
// the app would wait for a close that never comes.
std::string whyNoWindow()
{
    if (eacp::getEnvValue("DISPLAY").empty()
        && eacp::getEnvValue("WAYLAND_DISPLAY").empty())
        return "there is no display (neither DISPLAY nor WAYLAND_DISPLAY is set)";

    return {};
}

void releaseOwnConsole()
{
}

} // namespace MakeASound::MSValidator::UI
