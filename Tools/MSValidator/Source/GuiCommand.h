#pragma once

#include <MakeASound/Common/Common.h>

#include <optional>
#include <string>

namespace MakeASound::MSValidator
{

// `MSValidator gui [<plugin>]`, or `MSValidator` with no arguments: the window
// (MSValidatorUI). Decided in main() before eacp's loop starts, since the GUI
// runs as an app (Apps::run) and the rest of the tool as a console body
// (Apps::runConsole). Graphics-free, so it lives in the core and the tests read
// it without a display.

// What the window opens with.
struct GuiRequest
{
    // The plugin given on the command line, as given; empty for none. Kept for
    // plugin selection (plan.md, phase 4, R4).
    std::string pluginPath;
};

// A `gui` command line, parsed. `exitCode` is set when there is nothing to open:
// --help (printed, 0) or arguments that made no sense (the error printed, 2).
// `implicit` is set for an empty command line: the window when one can show
// here, and otherwise the command line as before (an empty one, which says
// "nothing to validate" and exits 2), never `gui`'s "no window" error.
struct GuiLaunch
{
    GuiRequest request;
    std::optional<int> exitCode;
    bool implicit = false;
};

inline constexpr auto guiCommand = "gui";

// True when `arguments` (without the program) ask for the window: none at all,
// or `gui` first and no worker argument anywhere, so a worker invocation is
// never taken for it, whatever else its command line holds.
bool isGuiCommandLine(const Vector<std::string>& arguments);

// The arguments after `gui`.
GuiLaunch parseGuiCommandLine(const Vector<std::string>& arguments);

// The command line eacp stored (Apps::setCommandLineArgs), read as above: empty
// when it asks for no window; `implicit` when it is empty.
std::optional<GuiLaunch> requestedGui();

} // namespace MakeASound::MSValidator
