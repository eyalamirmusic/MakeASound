// MSValidator: validates audio plugins with MakeASoundValidator's tests, each
// test (or each plugin) in a worker process that is this binary relaunched, with
// auval and aaxval as jobs beside them. See App.h for the modes, and --help.
//
// Everything runs on the main thread of a live eacp event loop: a worker needs
// one to load a plugin, and the command line runs there too so every mode
// shares one exit path. The GUI (phase 4) will be a third branch here.

#include "App.h"

#include <eacp/Core/App/App.h>

int main(int argc, char** argv)
{
    // The embedded Info.plist says LSUIElement, which keeps this process and
    // every worker off the Dock from the first frame; runConsole hides the icon
    // as well, for a build that lost the section.
    return eacp::Apps::runConsole(
        argc, argv, MakeASound::MSValidator::runFromCommandLine);
}
