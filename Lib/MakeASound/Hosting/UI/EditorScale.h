#pragma once

// Internal to the hosted editors: the scale of a plugin whose window API speaks
// physical pixels (EditorScale-<os>.cpp).

#include "NativeViewContainer.h"

#include <functional>

namespace MakeASound::Hosting::EditorScale
{

// Physical pixels per point for the native window: 1 on macOS, the window's DPI
// on Windows, the surface's backing scale on Linux. Either may be null before
// the view is in a window.
float scaleFor(eacp::Graphics::NativeChildSurface* surface,
               void* nativeParent) noexcept;

// Calls onChange when the scale moves without a resize (the surface's
// onBackingScaleChanged on Windows and Linux); nothing on macOS, whose points
// never change with it.
void watchScale(eacp::Graphics::NativeChildSurface& surface,
                std::function<void()> onChange);

// The container of an editor that follows its scale: sized to `initialSize`,
// with onChange called after each resize and each scale change.
inline OwningPointer<NativeViewContainer>
    makeContainer(EditorSize initialSize, std::function<void()> onChange)
{
    auto container = EA::makeOwned<NativeViewContainer>(initialSize);
    container->onResized = [onChange](int, int) { onChange(); };
    watchScale(*container, std::move(onChange));
    return container;
}

} // namespace MakeASound::Hosting::EditorScale
