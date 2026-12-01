#pragma once

#include <string>

// What the GUI mode does differently per platform, in GuiPlatform-Windows.cpp,
// -Linux.cpp and -Default.cpp. Both run before eacp's loop starts, and only in
// GUI mode: the command line and the workers never call them.
namespace MakeASound::MSValidator::UI
{

// Why no window can show here, or empty: Linux with neither an X11 nor a
// Wayland display; Windows' session 0 (a service, or the stock sshd), which has
// no desktop. EACP_HEADLESS, the same everywhere, is Gui-On.cpp's.
std::string whyNoWindow();

// MSValidator is a console-subsystem binary on Windows, so started from
// Explorer or a shortcut it gets a console window of its own: that one is
// freed (and closes). A console shared with a terminal it was started from is
// kept, for its log. Nothing elsewhere.
void releaseOwnConsole();

} // namespace MakeASound::MSValidator::UI
