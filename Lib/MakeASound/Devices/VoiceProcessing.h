#pragma once

#include "AudioSession.h"
#include "DeviceInfo.h"

namespace MakeASound
{

// Whether this build can open a voice-processing stream (VoiceProcessingOptions):
// true on macOS and iOS, false everywhere else, where asking for one fails with
// Error::NOT_SUPPORTED.
bool isVoiceProcessingAvailable();

// Whether DeviceManager::start hands this config to the voice-processing backend
// instead of miniaudio.
bool wantsVoiceProcessing(const StreamConfig& config);

// What a voice-processing open refuses before touching the platform: NOT_SUPPORTED
// where there is none, NO_DEVICES_FOUND with no input side (the processing is of the
// microphone), INVALID_PARAMETER for a negative rate or block size. NoError for a
// config that does not ask for voice processing at all.
Error validateVoiceProcessingConfig(const StreamConfig& config);

// The session a voice-processing stream runs in: PlayAndRecord, VoiceChat unless
// the app named a mode other than Default, and defaultToSpeaker so a phone does
// not route the far end to the receiver. Everything else is the app's.
SessionConfig makeVoiceSessionConfig(const SessionConfig& base);

} // namespace MakeASound
