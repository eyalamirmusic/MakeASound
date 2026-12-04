#include "HostedCLAPEditor.h"

#include <cstdint>

namespace MakeASound::Hosting::CLAPEditorPlatform
{

const char* windowApi() noexcept
{
    return CLAP_WINDOW_API_X11;
}

// The surface's handle is the X11 window id widened into the pointer.
clap_window windowFor(void* nativeParent) noexcept
{
    auto window = clap_window {};
    window.api = CLAP_WINDOW_API_X11;
    window.x11 = static_cast<clap_xwnd>(reinterpret_cast<uintptr_t>(nativeParent));
    return window;
}

// x11 sizes are physical pixels, and X11 has no per-window scale a plugin could
// read: set_scale is the only way it learns one.
bool usesScale() noexcept
{
    return true;
}

} // namespace MakeASound::Hosting::CLAPEditorPlatform
