#include "EditorWindows.h"
#include "EditorWindowsPlatform.h"

namespace MakeASound::MSValidator
{

// macOS: a process of the logged-in user can always open a window; a headless
// eacp makes it and never shows it, which the editor tests are content with.
std::string whyNoEditorWindows()
{
    return {};
}

void chooseWindowSystem() {}

} // namespace MakeASound::MSValidator
