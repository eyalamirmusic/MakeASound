#pragma once

#include "StreamBackend.h"

#include <functional>

namespace MakeASound
{

// The stream backend DeviceManager hands a voice-processing config to. Internal.
class VoiceProcessingBackend : public StreamBackend
{
public:
    // Applied without re-opening. INVALID_USE while nothing is running.
    virtual Error setOptions(const VoiceProcessingOptions& options) = 0;

    // DeviceManager points this at the miniaudio backend's notifyHost.
    std::function<void(DeviceNotification)> notify = [](DeviceNotification) {};
};

// VoiceIO-Factory.cpp on Apple; NullVoiceIO-Factory.cpp (null) elsewhere.
OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend();

} // namespace MakeASound
