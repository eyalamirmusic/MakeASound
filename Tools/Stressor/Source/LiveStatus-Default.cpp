#include "LiveStatus.h"

#include <sys/ioctl.h>
#include <unistd.h>

namespace MakeASound::Stressor
{

std::optional<int> terminalColumns()
{
    if (isatty(STDOUT_FILENO) == 0)
        return std::nullopt;

    auto size = winsize();

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) != 0 || size.ws_col == 0)
        return 80;

    return static_cast<int>(size.ws_col);
}

} // namespace MakeASound::Stressor
