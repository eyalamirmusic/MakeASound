#pragma once

#include "../Devices/DeviceInfo.h"

#include <AudioToolbox/AudioToolbox.h>

#include <functional>

namespace MakeASound::VoiceIO
{

enum class PlatformEvent
{
    // The unit followed the new route.
    Rerouted,

    // The route moved to a device the unit is not on.
    ReroutedNeedsReopen,

    DeviceLost,

    InterruptionBegan,
    InterruptionEnded,

    // The only interruption end that re-opens.
    InterruptionEndedShouldResume,

    // Every unit is dead.
    ServicesReset
};

// Called on any OS thread. Must not block on anything the backend holds while it
// destroys a watcher.
using PlatformEventHandler = std::function<void(PlatformEvent)>;

// Call on an uninitialised unit. A device that cannot be selected keeps the default.
void selectDevices(AudioUnit unit, const StreamConfig& config);

// Destroying it removes every listener before it returns.
class PlatformWatcher
{
public:
    virtual ~PlatformWatcher() = default;
};

OwningPointer<PlatformWatcher> watchPlatform(const StreamConfig& config,
                                             const PlatformEventHandler& handler);

} // namespace MakeASound::VoiceIO
