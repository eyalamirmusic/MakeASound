#include "LiveStatus.h"

#include <windows.h>

namespace MakeASound::Stressor
{

// A console's screen buffer answers only when stdout is that console, not a
// pipe or a file.
std::optional<int> terminalColumns()
{
    const auto output = GetStdHandle(STD_OUTPUT_HANDLE);

    if (output == nullptr || output == INVALID_HANDLE_VALUE)
        return std::nullopt;

    auto info = CONSOLE_SCREEN_BUFFER_INFO();

    if (GetConsoleScreenBufferInfo(output, &info) == 0)
        return std::nullopt;

    const auto columns = info.srWindow.Right - info.srWindow.Left + 1;
    return columns > 0 ? static_cast<int>(columns) : 80;
}

} // namespace MakeASound::Stressor
