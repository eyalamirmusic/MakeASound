#include "DpiAwareness.h"

#include <windows.h>

namespace MakeASound::Validator
{

bool hasDpiAwarenessTest() noexcept
{
    return true;
}

// As JUCE's: only a thread that is per-monitor aware is switched, to unaware,
// and the context it had is what the destructor sets back.
ScopedDpiAwarenessDisabler::ScopedDpiAwarenessDisabler()
{
    const auto current = GetThreadDpiAwarenessContext();

    if (GetAwarenessFromDpiAwarenessContext(current)
        != DPI_AWARENESS_PER_MONITOR_AWARE)
        return;

    previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
}

ScopedDpiAwarenessDisabler::~ScopedDpiAwarenessDisabler()
{
    if (previous != nullptr)
        SetThreadDpiAwarenessContext(static_cast<DPI_AWARENESS_CONTEXT>(previous));
}

} // namespace MakeASound::Validator
