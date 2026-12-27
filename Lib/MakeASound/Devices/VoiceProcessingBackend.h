#pragma once

#include "StreamBackend.h"

namespace MakeASound
{

// The stream backend DeviceManager hands a voice-processing config to. Internal.
class VoiceProcessingBackend : public StreamBackend
{
public:
    // Applied without re-opening. INVALID_USE while nothing is running.
    virtual Error setOptions(const VoiceProcessingOptions& options) = 0;
};

// VoiceIO-Factory.cpp on Apple; NullVoiceIO-Factory.cpp (null) elsewhere.
OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend();

} // namespace MakeASound
