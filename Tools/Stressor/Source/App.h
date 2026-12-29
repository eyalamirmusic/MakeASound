#pragma once

#include <MakeASound/Validator/Editors.h>

namespace MakeASound::Stressor
{

// The whole tool, over the command line eacp's runConsole stored:
//
//   Stressor [validate] [options] <plugin>...      validate (the parent)
//   Stressor list-tests [--strictness-level N]     the catalogue
//   Stressor gui [<plugin>]                        the window (Main.cpp,
//                                                     UI/Gui.h), not this
//   Stressor --makeasound-validate <request>       a validation worker
//   Stressor --makeasound-scan <target>            a scan worker
//   Stressor --makeasound-vst3validator <args>     Steinberg's validator
//                                                     (Main.cpp,
//                                                     VST3ValidatorWorker.h),
//                                                     not this
//
// Workers first: their command lines are the protocols', not the tool's. Call
// on the main thread with eacp's event loop available. `editors` is what the
// editor tests open editors with, in a validation worker and in process
// (StressorEditors' editorSupport(); without it they open none).
int runFromCommandLine(const Validator::EditorSupport& editors = {});

} // namespace MakeASound::Stressor
