#include "VoiceIOPlatform.h"

#import <AVFoundation/AVFoundation.h>

#include <vector>

namespace MakeASound::VoiceIO
{
namespace
{
class SessionWatcher final : public PlatformWatcher
{
public:
    explicit SessionWatcher(const PlatformEventHandler& handlerToUse)
        : handler(handlerToUse)
    {
        @autoreleasepool
        {
            auto* center = [NSNotificationCenter defaultCenter];
            auto* session = [AVAudioSession sharedInstance];

            auto events = handler;

            auto observe = [&](NSNotificationName name, void (^block)(NSNotification*))
            {
                id token = [center addObserverForName:name
                                               object:session
                                                queue:nil
                                           usingBlock:block];
                observers.push_back(token);
            };

            observe(AVAudioSessionRouteChangeNotification,
                    ^(NSNotification*) { events(PlatformEvent::Rerouted); });

            observe(AVAudioSessionInterruptionNotification,
                    ^(NSNotification* note)
                    {
                        auto type = [note.userInfo[AVAudioSessionInterruptionTypeKey]
                            unsignedIntegerValue];
                        auto options =
                            [note.userInfo[AVAudioSessionInterruptionOptionKey]
                                unsignedIntegerValue];
                        auto resume =
                            (options & AVAudioSessionInterruptionOptionShouldResume)
                            != 0;

                        if (type == AVAudioSessionInterruptionTypeBegan)
                            events(PlatformEvent::InterruptionBegan);
                        else if (resume)
                            events(PlatformEvent::InterruptionEndedShouldResume);
                        else
                            events(PlatformEvent::InterruptionEnded);
                    });

            observe(AVAudioSessionMediaServicesWereResetNotification,
                    ^(NSNotification*) { events(PlatformEvent::ServicesReset); });
        }
    }

    ~SessionWatcher() override
    {
        @autoreleasepool
        {
            auto* center = [NSNotificationCenter defaultCenter];

            for (id token: observers)
                [center removeObserver:token];
        }
    }

private:
    PlatformEventHandler handler;
    std::vector<id> observers;
};
} // namespace

void selectDevices(AudioUnit, const StreamConfig&)
{
}

OwningPointer<PlatformWatcher> watchPlatform(const StreamConfig&,
                                             const PlatformEventHandler& handler)
{
    return EA::makeOwned<SessionWatcher>(handler);
}

} // namespace MakeASound::VoiceIO
