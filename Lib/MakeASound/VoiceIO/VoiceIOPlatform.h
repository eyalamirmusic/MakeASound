#pragma once

#include "../Devices/DeviceInfo.h"

#include <AudioToolbox/AudioToolbox.h>

#include <functional>

namespace MakeASound::VoiceIO
{

// What the platform says about the route while a voice-processing unit runs, in the
// backend's terms: what to tell the host and whether to re-open.
enum class PlatformEvent
{
    // The route moved and the unit followed it.
    Rerouted,

    // The route moved to a device the unit is not on (a new default on macOS).
    ReroutedNeedsReopen,

    // A device the unit was on went away.
    DeviceLost,

    InterruptionBegan,
    InterruptionEnded,

    // The system asks for playback to resume; only this one re-opens.
    InterruptionEndedShouldResume,

    // The audio daemon restarted; every unit is dead.
    ServicesReset
};

// Delivered on whatever OS thread raised the event. It must not block on anything
// the backend holds while tearing a watcher down.
using PlatformEventHandler = std::function<void(PlatformEvent)>;

// Points the unit at the config's devices where an app may choose them: macOS sets
// kAudioOutputUnitProperty_CurrentDevice on the input (1) and output (0) elements
// for any side that is not the system default; iOS follows the session's route and
// does nothing. Called on an uninitialised unit. A device that cannot be selected
// leaves the default in place rather than failing the open.
void selectDevices(AudioUnit unit, const StreamConfig& config);

// Listens for route changes, lost devices and interruptions for as long as it
// lives. Destroying it removes every listener before it returns.
class PlatformWatcher
{
public:
    virtual ~PlatformWatcher() = default;
};

OwningPointer<PlatformWatcher> watchPlatform(const StreamConfig& config,
                                             const PlatformEventHandler& handler);

} // namespace MakeASound::VoiceIO
