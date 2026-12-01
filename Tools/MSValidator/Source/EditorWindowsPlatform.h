#pragma once

#include <string>

namespace MakeASound::MSValidator
{

// Why this process cannot show an editor in a window now, or empty when it can.
// One TU per platform: EditorWindowsPlatform-Linux.cpp, -Windows.cpp and
// -Default.cpp, which also define chooseWindowSystem() (EditorWindows.h).
std::string whyNoEditorWindows();

} // namespace MakeASound::MSValidator
