// Compiled once, into MakeASoundAU, with ARC. It defines no Objective-C class:
// those are each module's own, in CocoaUI.mm, which forwards here.
#include "CocoaView.h"
#include "Adapter.h"
#include "CocoaUI.h"
#include "ViewPlacement.h"
#include "../UI/GenericEditor.h"
#include "../../Common/AudioUnitProperties-Apple.h"

#include <eacp/Core/Utils/Environment.h>
#include <eacp/Graphics/View/View.h>
#include <eacp/Graphics/Window/EmbeddedView.h>

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

namespace MakeASound::AU
{

namespace
{

// The editor's host: it points into the view's state, which outlives the editor.
struct ViewHost final : EditorHost
{
    bool resizeEditor(EditorSize size) override;

    // Logic gives an AU window no grip, so the editor draws its own.
    bool drawsResizeHandle() const override { return false; }

    CocoaView* state = nullptr;
};

} // namespace

struct CocoaView
{
    OwningPointer<Editor> editor;
    OwningPointer<eacp::Graphics::EmbeddedView> embedded;
    ViewHost viewHost;

    // Weak: the view owns this state.
    __weak NSView* view = nil;

    // The adapter's key for the view's closer: the view, bridged, while attached.
    void* key = nullptr;

    // Null once the editor closed: the adapter closes it before it goes.
    Adapter* owner = nullptr;
    Adapter* adapter = nullptr;

    bool attached = false;

    // Both resize directions post the same frame change; without this each
    // re-triggers the other.
    bool applyingResize = false;

    // The on-screen check is an opening correction, run once per view.
    bool placedWindow = false;
};

namespace
{

ViewFrame frameOf(NSRect rect)
{
    return {rect.origin.x, rect.origin.y, rect.size.width, rect.size.height};
}

bool isContentView(NSView* view)
{
    return view.window != nil && view == view.window.contentView;
}

bool isHostPluginContainer(NSView* view)
{
    auto* parent = view.superview;

    return parent != nil
           && AU::isHostPluginContainer(
               frameOf(parent.frame), isContentView(parent), frameOf(view.frame));
}

// launchctl setenv MAKEASOUND_AU_VIEW_TRACE 1 before starting the host: the
// hosts worth tracing are sandboxed and read launchd's environment.
bool isTraceEnabled()
{
    static const auto enabled = eacp::getEnv("MAKEASOUND_AU_VIEW_TRACE").has_value();
    return enabled;
}

void traceViewChain(NSView* view)
{
    auto depth = 0;

    for (auto* current = view; current != nil; current = current.superview)
    {
        auto frame = current.frame;

        NSLog(@"[MakeASound AU]   %d: %@ %.0f,%.0f %.0fx%.0f%@%@",
              depth++,
              NSStringFromClass([current class]),
              frame.origin.x,
              frame.origin.y,
              frame.size.width,
              frame.size.height,
              current.isFlipped ? @" flipped" : @"",
              isContentView(current) ? @" <- window contentView" : @"");
    }
}

NSScreen* screenOf(NSWindow* window)
{
    return window.screen != nil ? window.screen : NSScreen.mainScreen;
}

// Sizing, placing and ordering the window front land over several run-loop
// turns, so one early correction is overwritten by the placement it fixes.
constexpr auto containAttempts = 12;
constexpr auto containIntervalSeconds = 0.05;

void closeEditor(CocoaView& state)
{
    state.owner = nullptr;

    if (state.editor && state.attached)
    {
        state.editor->onRemoved();
        state.editor->setHost(nullptr);
    }

    state.attached = false;
    state.embedded.reset();
    state.editor.reset();
}

// A host sizes its plugin window from the view it parented, so resizing
// ourselves is the request. A host-driven resize needs no code: the mask has
// AppKit resize this view with its container, unconstrained.
bool resizeView(CocoaView& state, NSView* view, int width, int height)
{
    auto size = NSMakeSize(width, height);

    if (state.applyingResize || NSEqualSizes(size, view.frame.size))
        return true;

    state.applyingResize = true;

    [CATransaction begin];
    [CATransaction setValue:(id) kCFBooleanTrue forKey:kCATransactionDisableActions];

    auto before = view.frame;
    auto container = isHostPluginContainer(view);

    if (container)
        [view.superview setFrameSize:size];

    [view setFrameSize:size];

    [CATransaction commit];

    state.applyingResize = false;

    if (isTraceEnabled())
        NSLog(@"[MakeASound AU] resize %.0fx%.0f -> %.0fx%.0f, superview %.0fx%.0f%@",
              before.size.width,
              before.size.height,
              size.width,
              size.height,
              view.superview.frame.size.width,
              view.superview.frame.size.height,
              container ? @" (container, resized)" : @" (host's, left alone)");

    // The editor has its new bounds before the drag that asked continues.
    [view layoutSubtreeIfNeeded];

    return true;
}

// Moves the window inside the screen's visible frame when it exists to hold
// the editor. Whether the move took only the next read of the frame can tell:
// in Logic's view service the window is a stand-in and refuses every move.
void containWindow(NSView* view, bool trace)
{
    auto* window = view.window;
    auto* screen = screenOf(window);

    if (window == nil || screen == nil)
        return;

    auto frame = frameOf(window.frame);
    auto visible = frameOf(screen.visibleFrame);
    auto ours = isEditorWindow(frame, frameOf(view.frame));
    auto origin = containedOrigin(frame, visible);
    auto moving = ours && (origin.x != frame.x || origin.y != frame.y);

    if (isTraceEnabled() && (trace || moving))
        NSLog(@"[MakeASound AU] contain %@ | window %.0f,%.0f %.0fx%.0f | visible "
              @"%.0f,%.0f %.0fx%.0f | -> %.0f,%.0f%@",
              ours ? @"(editor window)" : @"(host's window, left alone)",
              frame.x,
              frame.y,
              frame.width,
              frame.height,
              visible.x,
              visible.y,
              visible.width,
              visible.height,
              origin.x,
              origin.y,
              moving ? @" MOVING" : @"");

    if (moving)
        [window setFrameOrigin:NSMakePoint(origin.x, origin.y)];
}

// Once, from the last attempt: a shrink that re-measured would chase its own
// result down to the floor.
void shrinkToFitVisibleFrame(CocoaView& state, NSView* view)
{
    auto* window = view.window;
    auto* screen = screenOf(window);

    if (window == nil || screen == nil || !state.editor
        || !state.editor->canRequestResize())
        return;

    auto overhang = NSMinY(screen.visibleFrame) - NSMinY(window.frame);
    auto size = shrinkToFit(frameOf(view.frame), overhang);

    if (isTraceEnabled() && overhang > 0.0)
        NSLog(@"[MakeASound AU] %.0f off the bottom: %@",
              overhang,
              size ? [NSString stringWithFormat:@"shrinking to %dx%d",
                                                size->width,
                                                size->height]
                   : @"shrink declined");

    if (size)
        state.editor->requestResize(*size);
}

void containWindowAttempt(CocoaView& state, NSView* view, int attempt)
{
    if (view.window == nil)
        return;

    auto isLast = attempt + 1 >= containAttempts;
    containWindow(view, attempt == 0 || isLast);

    if (isLast)
    {
        shrinkToFitVisibleFrame(state, view);
        return;
    }

    // The state lives as long as the view, so a view still there has it.
    __weak NSView* weakView = view;
    auto* statePtr = &state;

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                 static_cast<int64_t>(containIntervalSeconds
                                                      * NSEC_PER_SEC)),
                   dispatch_get_main_queue(),
                   ^{
                     auto* strongView = weakView;

                     if (strongView != nil)
                         containWindowAttempt(*statePtr, strongView, attempt + 1);
                   });
}

bool ViewHost::resizeEditor(EditorSize size)
{
    auto* strongView = state != nullptr ? state->view : nil;
    return strongView != nil
           && resizeView(*state, strongView, size.width, size.height);
}

} // namespace

void CocoaViewDeleter::operator()(CocoaView* view) const noexcept
{
    if (view->owner != nullptr)
        view->owner->removeViewCloser(view->key);

    closeEditor(*view);
    delete view;
}

CocoaViewPtr createCocoaView(AudioUnit unit)
{
    auto* adapter = static_cast<Adapter*>(nullptr);

    if (getProperty(unit, adapterProperty, adapter) != noErr || adapter == nullptr)
        return {};

    auto created = adapter->plugin().createEditor();

    if (!created)
        created = EA::makeOwned<GenericEditor>(adapter->plugin());

    auto state = CocoaViewPtr {new CocoaView};
    state->editor = std::move(created);
    state->adapter = adapter;
    state->viewHost.state = state.get();

    return state;
}

CocoaViewSize initialCocoaViewSize(const CocoaView& view) noexcept
{
    auto size = view.editor->constraints().constrain(view.editor->initialSize());
    return {size.width, size.height};
}

void attachCocoaView(CocoaView& state, void* nsView)
{
    auto* view = (__bridge NSView*) nsView;
    auto limits = state.editor->constraints();
    auto size = initialCocoaViewSize(state);

    // A host reads the mask to decide whether its window gets a resize grip.
    view.autoresizingMask = limits.resizable
                                ? (NSViewWidthSizable | NSViewHeightSizable)
                                : NSViewNotSizable;

    state.embedded = EA::makeOwned<eacp::Graphics::EmbeddedView>(
        nsView, eacp::Graphics::EmbeddedViewOptions {size.width, size.height});
    state.embedded->setContentView(state.editor->view());

    state.view = view;
    state.editor->setHost(&state.viewHost);
    state.attached = true;
    state.editor->onAttached();

    // The host owns the view past the unit (Logic disposes the unit first), so
    // the adapter closes it while the plugin still lives. Weak: the adapter
    // holding the view strongly would keep it from ever being freed.
    state.owner = state.adapter;
    state.key = nsView;

    __weak NSView* weakView = view;
    auto* statePtr = &state;

    state.adapter->addViewCloser(nsView,
                                 [weakView, statePtr]
                                 {
                                     auto* strongView = weakView;

                                     if (strongView != nil)
                                         closeEditor(*statePtr);
                                 });
}

void cocoaViewMovedToWindow(CocoaView& state)
{
    auto* view = state.view;

    if (view == nil || view.window == nil || state.placedWindow || !state.editor)
        return;

    state.placedWindow = true;

    if (isTraceEnabled())
    {
        NSLog(@"[MakeASound AU] parented into %@; view chain:",
              NSStringFromClass([view.window class]));
        traceViewChain(view);
    }

    containWindowAttempt(state, view, 0);
}

} // namespace MakeASound::AU
