#include "SessionInterruptions.h"

#import <AVFoundation/AVFoundation.h>

namespace MakeASound
{
namespace
{
void deliver(NSNotification* note, const InterruptionHandler& handler)
{
    auto type =
        [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
    auto options =
        [note.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];

    auto began = type == AVAudioSessionInterruptionTypeBegan;
    auto resume = (options & AVAudioSessionInterruptionOptionShouldResume) != 0;

    handler(began, !began && resume);
}

class SessionInterruptionWatcher final : public InterruptionWatcher
{
public:
    explicit SessionInterruptionWatcher(const InterruptionHandler& handlerToUse)
        : handler(handlerToUse)
    {
        @autoreleasepool
        {
            // Copied into the block. No queue, so nothing waits on a main run loop
            // that a command-line host does not have.
            auto events = handler;

            auto* center = [NSNotificationCenter defaultCenter];

            observer = [center addObserverForName:AVAudioSessionInterruptionNotification
                                           object:[AVAudioSession sharedInstance]
                                            queue:nil
                                       usingBlock:^(NSNotification* note) {
                                           deliver(note, events);
                                       }];
        }
    }

    ~SessionInterruptionWatcher() override
    {
        @autoreleasepool
        {
            [[NSNotificationCenter defaultCenter] removeObserver:observer];
        }
    }

private:
    InterruptionHandler handler;
    id observer = nil;
};
} // namespace

OwningPointer<InterruptionWatcher>
    watchInterruptions(const InterruptionHandler& handler)
{
    return EA::makeOwned<SessionInterruptionWatcher>(handler);
}

} // namespace MakeASound
