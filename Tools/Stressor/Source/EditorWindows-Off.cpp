#include "EditorWindows.h"

namespace MakeASound::Stressor
{

// A build without eacp's graphics, so without MakeASoundHostedEditor: the editor
// tests open nothing.
Validator::EditorSupport editorSupport()
{
    return {.unavailableReason = "this Stressor was built without eacp's "
                                 "graphics (no MakeASoundHostedEditor), so it "
                                 "shows no editor"};
}

void chooseWindowSystem() {}

} // namespace MakeASound::Stressor
