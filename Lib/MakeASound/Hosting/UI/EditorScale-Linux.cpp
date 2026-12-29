#include "EditorScale.h"

namespace MakeASound::Hosting::EditorScale
{

// The X11 window's scale (Xft.dpi over 96 for a toplevel); 1 before the surface
// is in a window.
float scaleFor(eacp::Graphics::NativeChildSurface* surface, void*) noexcept
{
    return surface != nullptr ? surface->backingScale() : 1.f;
}

// A display's DPI changes without resizing anything.
void watchScale(eacp::Graphics::NativeChildSurface& surface,
                std::function<void()> onChange)
{
    surface.onBackingScaleChanged = [onChange = std::move(onChange)](float)
    { onChange(); };
}

} // namespace MakeASound::Hosting::EditorScale
