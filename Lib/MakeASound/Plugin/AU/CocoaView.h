#pragma once

#include <AudioToolbox/AudioToolbox.h>

#include <memory>

namespace MakeASound::AU
{

// The AU v2 view's state and behaviour, compiled once into MakeASoundAU
// (CocoaView.mm). Each module's CocoaUI.mm keeps only the Objective-C classes,
// named for its bundle since the runtime is one per process, and forwards here.
// Plain C++: the view travels as a bridged void*, so the per-module file includes
// no adapter, editor or graphics header.
struct CocoaView;

// Unregisters the view from its adapter and closes its editor.
struct CocoaViewDeleter
{
    void operator()(CocoaView* view) const noexcept;
};

using CocoaViewPtr = std::unique_ptr<CocoaView, CocoaViewDeleter>;

struct CocoaViewSize
{
    int width = 0;
    int height = 0;
};

// The editor of the unit's plugin (its own, or a GenericEditor), not yet shown;
// null when the unit does not answer adapterProperty. Throws what creating the
// editor throws.
CocoaViewPtr createCocoaView(AudioUnit unit);

// The constrained size the NSView opens at.
CocoaViewSize initialCocoaViewSize(const CocoaView& view) noexcept;

// Shows the editor in `nsView`, the module's NSView, already sized to
// initialCocoaViewSize, and registers it with the adapter, which closes it if
// the unit goes first. The view must own `view`.
void attachCocoaView(CocoaView& view, void* nsView);

// From the NSView's viewDidMoveToWindow, after super's.
void cocoaViewMovedToWindow(CocoaView& view);

} // namespace MakeASound::AU
