// Compiled into each <Name>-AU module, with ARC, under class names the module's
// bundle id and version make unique: the Objective-C runtime is one per process
// and every loaded .component registers its classes into it. Only the classes
// live here; their state and behaviour are CocoaView.mm's, compiled once into
// MakeASoundAU, so this file includes no adapter, editor or graphics header.
#include "CocoaUI.h"
#include "CocoaView.h"

#import <AppKit/AppKit.h>
#import <AudioToolbox/AUCocoaUIView.h>

#define MAKEASOUND_AU_JOIN2(a, b) a##b
#define MAKEASOUND_AU_JOIN(a, b) MAKEASOUND_AU_JOIN2(a, b)
#define MAKEASOUND_AU_VIEW MAKEASOUND_AU_VIEW_CLASS
#define MAKEASOUND_AU_FACTORY MAKEASOUND_AU_JOIN(MAKEASOUND_AU_VIEW_CLASS, Factory)

@interface MAKEASOUND_AU_VIEW : NSView
// Takes ownership of `view`, also when it returns nil or throws.
- (instancetype)initWithCocoaView:(MakeASound::AU::CocoaView*)view;
@end

@implementation MAKEASOUND_AU_VIEW
{
    MakeASound::AU::CocoaViewPtr state;
}

- (instancetype)initWithCocoaView:(MakeASound::AU::CocoaView*)view
{
    auto owned = MakeASound::AU::CocoaViewPtr {view};
    auto size = MakeASound::AU::initialCocoaViewSize(*owned);
    self = [super initWithFrame:NSMakeRect(0, 0, size.width, size.height)];

    if (self == nil)
        return nil;

    state = std::move(owned);
    MakeASound::AU::attachCocoaView(*state, (__bridge void*) self);

    return self;
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];

    if (state)
        MakeASound::AU::cocoaViewMovedToWindow(*state);
}

// Here rather than in the ivar's destructor, which runs after NSView's dealloc.
- (void)dealloc
{
    state.reset();
}

@end

@interface MAKEASOUND_AU_FACTORY : NSObject <AUCocoaUIBase>
@end

@implementation MAKEASOUND_AU_FACTORY

- (unsigned)interfaceVersion
{
    return 0;
}

- (NSView*)uiViewForAudioUnit:(AudioUnit)unit withSize:(NSSize)preferredSize
{
    (void) preferredSize;

    try
    {
        auto created = MakeASound::AU::createCocoaView(unit);

        if (!created)
            return nil;

        return [[MAKEASOUND_AU_VIEW alloc] initWithCocoaView:created.release()];
    }
    catch (...)
    {
        return nil;
    }
}

@end

namespace MakeASound::AU
{

CocoaViewInfo cocoaViewInfo()
{
    auto* factory = [MAKEASOUND_AU_FACTORY class];
    auto* bundle = [NSBundle bundleForClass:factory];

    return {static_cast<CFStringRef>(CFBridgingRetain(NSStringFromClass(factory))),
            static_cast<CFURLRef>(CFBridgingRetain(bundle.bundleURL))};
}

} // namespace MakeASound::AU
