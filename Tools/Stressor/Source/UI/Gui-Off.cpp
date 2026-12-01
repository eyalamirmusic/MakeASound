#include "Gui.h"

#include <eacp/Core/Utils/Console.h>

namespace MakeASound::Stressor::UI
{

int runGui(const GuiRequest&, const Validator::EditorSupport&)
{
    eacp::Console::printError(
        "Stressor gui: this build has no window (built without eacp's UI)");
    return 1;
}

bool canShowWindow()
{
    return false;
}

} // namespace MakeASound::Stressor::UI
