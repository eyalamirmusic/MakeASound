#pragma once

#include "../Common/Common.h"

#include <functional>

namespace MakeASound
{

// shouldResume is only ever set on an ending: the system asks for playback to come
// back (iOS's AVAudioSessionInterruptionOptionShouldResume).
using InterruptionHandler = std::function<void(bool began, bool shouldResume)>;

// Calls the handler on whatever thread the platform posts an interruption from, for
// as long as it lives. Destroying it removes the observer before it returns.
class InterruptionWatcher
{
public:
    virtual ~InterruptionWatcher() = default;
};

// Only iOS's session is interrupted: elsewhere this returns null.
OwningPointer<InterruptionWatcher>
    watchInterruptions(const InterruptionHandler& handler);

} // namespace MakeASound
