#pragma once

#include "AudioSession.h"
#include "DeviceInfo.h"

namespace MakeASound
{

// True on macOS and iOS.
bool isVoiceProcessingAvailable();

bool wantsVoiceProcessing(const StreamConfig& config);

// NOT_SUPPORTED off Apple, NO_DEVICES_FOUND without an input side, INVALID_PARAMETER
// for a negative rate or block size; NoError when voice processing is off.
Error validateVoiceProcessingConfig(const StreamConfig& config);

// `base` with PlayAndRecord, defaultToSpeaker, and VoiceChat unless it names a mode.
SessionConfig makeVoiceSessionConfig(const SessionConfig& base);

} // namespace MakeASound
