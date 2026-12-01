#pragma once

#include <MakeASound/Validator/Editors.h>

namespace MakeASound::MSValidator
{

// What MSValidator's editor tests open editors with: MakeASoundHostedEditor's
// hostedEditors() and an eacp window per editor (EditorWindows-On.cpp), when
// this process can show windows now; otherwise only the reason, and the editor
// tests treat every plugin as one with no editor: Linux without eacp's X11
// window system or an X11 DISPLAY, or headless; Windows in session 0 (a
// service, or the stock sshd), which has no desktop; a build without eacp's
// graphics (EditorWindows-Off.cpp). The MSValidatorEditors library, apart from
// MSValidatorCore so the scheduler and the command line link no graphics.
// Message thread, inside eacp's event loop.
Validator::EditorSupport editorSupport();

// Before eacp's loop starts: picks the window system hosted editors need, X11
// on Linux unless EACP_WINDOW_SYSTEM already names one, as Apps/PluginHost
// does; nothing elsewhere.
void chooseWindowSystem();

} // namespace MakeASound::MSValidator
