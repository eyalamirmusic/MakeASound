#pragma once

#include "StreamBackend.h"

#include <functional>

namespace MakeASound
{

// The stream backend DeviceManager hands a voice-processing config to. Internal.
class VoiceProcessingBackend : public StreamBackend
{
public:
    // Bypass, gain control, output mute and ducking on the running stream, without
    // re-opening it. INVALID_USE while nothing is running.
    virtual Error setOptions(const VoiceProcessingOptions& options) = 0;

    // Where this backend reports what the device did. DeviceManager points it at
    // the miniaudio backend's queue, so a host reads one stream of notifications
    // whichever backend is running.
    std::function<void(DeviceNotification)> notify = [](DeviceNotification) {};
};

// The one place a platform names its voice-processing backend: VoiceIO-Factory.cpp
// on Apple, NullVoiceIO-Factory.cpp elsewhere (selected in Lib/Devices.cmake), which
// returns null. isVoiceProcessingAvailable() is defined beside each.
OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend();

} // namespace MakeASound
