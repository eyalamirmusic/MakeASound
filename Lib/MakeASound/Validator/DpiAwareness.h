#pragma once

namespace MakeASound::Validator
{

// Whether this platform has pluginval's "Editor DPI Awareness" test: Windows
// only, where JUCE (JUCE_WIN_PER_MONITOR_DPI_AWARE, on by default) builds it.
// DpiAwareness-Windows.cpp, DpiAwareness-Default.cpp.
bool hasDpiAwarenessTest() noexcept;

// JUCE's ScopedDPIAwarenessDisabler: while it lives, windows the calling thread
// makes are DPI unaware, as a host that is not per-monitor aware would make
// them, when the thread was aware; the thread's awareness is set back when it
// is destroyed. A no-op off Windows. Message thread.
class ScopedDpiAwarenessDisabler
{
public:
    ScopedDpiAwarenessDisabler();
    ~ScopedDpiAwarenessDisabler();

    ScopedDpiAwarenessDisabler(const ScopedDpiAwarenessDisabler&) = delete;
    ScopedDpiAwarenessDisabler& operator=(const ScopedDpiAwarenessDisabler&) =
        delete;

    // Whether the thread was aware and is unaware now.
    bool disabled() const noexcept { return previous != nullptr; }

private:
    // The thread's DPI_AWARENESS_CONTEXT before, while disabled.
    void* previous = nullptr;
};

} // namespace MakeASound::Validator
