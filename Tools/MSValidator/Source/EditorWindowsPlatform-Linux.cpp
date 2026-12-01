#include "EditorWindows.h"
#include "EditorWindowsPlatform.h"

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/Utils/Environment.h>

namespace MakeASound::MSValidator
{

// A hosted editor parents into an X11 window (MakeASoundHostedEditor on Linux),
// so it needs eacp's X11 backend and a server to show it on, which a headless
// eacp does not open.
std::string whyNoEditorWindows()
{
    if (eacp::Apps::getAppEnvironment().headless)
        return "eacp is headless (EACP_HEADLESS=1), and a hosted editor needs an "
               "X11 window";

    if (eacp::getEnvValue("EACP_WINDOW_SYSTEM") != "x11")
        return "a hosted editor needs eacp's X11 window system "
               "(EACP_WINDOW_SYSTEM=x11)";

    if (eacp::getEnvValue("DISPLAY").empty())
        return "there is no X11 display (DISPLAY is not set)";

    return {};
}

void chooseWindowSystem()
{
    if (!eacp::getEnv("EACP_WINDOW_SYSTEM"))
        eacp::setEnv("EACP_WINDOW_SYSTEM", "x11");
}

} // namespace MakeASound::MSValidator
