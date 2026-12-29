// Stressor: validates audio plugins with MakeASoundValidator's tests, each
// test (or each plugin) in a worker process that is this binary relaunched, with
// auval as jobs beside them. See App.h for the modes, and --help.
//
// Two branches. `Stressor gui [<plugin>]` is the window (StressorUI), an
// eacp app, and so is `Stressor` with no arguments where a window can show
// (UI::canShowWindow); where none can, an empty command line stays the command
// line's ("nothing to validate", exit 2). Everything else (the command line and
// every worker) runs on the main thread of a live eacp event loop as a console
// body: a worker needs the loop to load a plugin, and the command line runs
// there too so those modes share one exit path. A worker's command line is never
// taken for `gui` (isGuiCommandLine), so workers are detected exactly as before.

#include "App.h"
#include "EditorWindows.h"
#include "GuiCommand.h"
#include "TimerResolution.h"
#include "UI/Gui.h"
#include "VST3ValidatorWorker.h"

#include <eacp/Core/App/App.h>

namespace
{
namespace Tool = MakeASound::Stressor;

// The editor tests' windows come from StressorEditors, the one part of the
// command line with graphics.
int run()
{
    return Tool::runFromCommandLine(Tool::editorSupport());
}
} // namespace

int main(int argc, char** argv)
{
    eacp::Apps::setCommandLineArgs(argc, argv);

    // Steinberg's validator as the "vst3 validator" job's worker, as its own
    // program would run: no event loop, no window system, nothing printed first.
    if (const auto code = Tool::runVST3ValidatorIfRequested())
        return *code;

    const auto timerResolution = Tool::ScopedTimerResolution();

    // Before the loop starts: hosted editors need X11 on Linux, and so does the
    // window, which will host them.
    Tool::chooseWindowSystem();

    const auto gui = Tool::requestedGui();

    // `gui` always takes this branch (and says so where no window can show); an
    // empty command line only where one can.
    if (gui.has_value() && (!gui->implicit || Tool::UI::canShowWindow()))
    {
        if (gui->exitCode.has_value())
            return *gui->exitCode;

        // The window's runs use this binary as their workers, and the same
        // editor support as the command line.
        return Tool::UI::runGui(gui->request, Tool::editorSupport());
    }

    // On macOS the bundle's Info.plist says LSUIElement, which keeps this
    // process and every worker off the Dock from the first frame; runConsole
    // hides the icon as well, for a binary run outside its bundle.
    return eacp::Apps::runConsole(run);
}
