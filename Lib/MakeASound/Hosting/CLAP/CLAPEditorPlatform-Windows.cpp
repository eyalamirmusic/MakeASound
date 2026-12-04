#include "HostedCLAPEditor.h"

namespace MakeASound::Hosting::CLAPEditorPlatform
{

const char* windowApi() noexcept
{
    return CLAP_WINDOW_API_WIN32;
}

clap_window windowFor(void* nativeParent) noexcept
{
    auto window = clap_window {};
    window.api = CLAP_WINDOW_API_WIN32;
    window.win32 = nativeParent;
    return window;
}

// win32 sizes are physical pixels, and set_scale is how the plugin hears the
// host's scale.
bool usesScale() noexcept
{
    return true;
}

} // namespace MakeASound::Hosting::CLAPEditorPlatform
