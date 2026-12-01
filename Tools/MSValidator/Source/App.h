#pragma once

#include <MakeASound/Validator/Editors.h>

namespace MakeASound::MSValidator
{

// The whole tool, over the command line eacp's runConsole stored:
//
//   MSValidator [validate] [options] <plugin>...      validate (the parent)
//   MSValidator list-tests [--strictness-level N]     the catalogue
//   MSValidator gui [<plugin>]                        the window (Main.cpp,
//                                                     UI/Gui.h), not this
//   MSValidator --makeasound-validate <request>       a validation worker
//   MSValidator --makeasound-aaxval <bundle> ...      an aaxval worker
//   MSValidator --makeasound-scan <target>            a scan worker
//
// Workers first: their command lines are the protocols', not the tool's. Call
// on the main thread with eacp's event loop available. `editors` is what the
// editor tests open editors with, in a validation worker and in process
// (MSValidatorEditors' editorSupport(); without it they open none).
int runFromCommandLine(const Validator::EditorSupport& editors = {});

} // namespace MakeASound::MSValidator
