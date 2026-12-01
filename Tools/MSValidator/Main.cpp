// MSValidator: validates audio plugins with MakeASoundValidator's tests, each
// test (or each plugin) in a worker process that is this binary relaunched, with
// auval and aaxval as jobs beside them. See App.h for the modes, and --help.
//
// Everything runs on the main thread of a live eacp event loop: a worker needs
// one to load a plugin, and the command line runs there too so every mode
// shares one exit path. The GUI (phase 4) will be a third branch here.

#include "App.h"
#include "EditorWindows.h"

#include <eacp/Core/App/App.h>

namespace
{
// The editor tests' windows come from MSValidatorEditors, the one part of the
// tool with graphics.
int run()
{
    namespace Tool = MakeASound::MSValidator;
    return Tool::runFromCommandLine(Tool::editorSupport());
}
} // namespace

int main(int argc, char** argv)
{
    // Before the loop starts: hosted editors need X11 on Linux.
    MakeASound::MSValidator::chooseWindowSystem();

    // The embedded Info.plist says LSUIElement, which keeps this process and
    // every worker off the Dock from the first frame; runConsole hides the icon
    // as well, for a build that lost the section.
    return eacp::Apps::runConsole(argc, argv, run);
}
