#pragma once

#include "../GuiCommand.h"

#include <MakeASound/Validator/Editors.h>

namespace MakeASound::MSValidator::UI
{

// `MSValidator gui`: the window, as an eacp app (Apps::run), returning its exit
// code. From main(), after the command line is stored and a worker invocation
// ruled out (requestedGui), and never inside another loop. Shows the Dock icon
// a console MSValidator hides (macOS) and frees a console made for it alone
// (Windows). `editors` is what the editor tests open editors with, as the
// command line passes it (MSValidatorEditors' editorSupport()): used by a run
// in process, which the window never starts, and kept so the two agree. The
// MSValidatorUI library, the one part of the tool with eacp's UI; built
// without eacp's UI (Gui-Off.cpp) it says so and returns 1.
int runGui(const GuiRequest& request, const Validator::EditorSupport& editors = {});

// Whether runGui would open a window here: false under EACP_HEADLESS, where
// GuiPlatform.h's whyNoWindow() finds no display or desktop, and in a build
// without eacp's UI. main() asks before taking an empty command line for the
// window, so that one falls back to the command line instead.
bool canShowWindow();

} // namespace MakeASound::MSValidator::UI
