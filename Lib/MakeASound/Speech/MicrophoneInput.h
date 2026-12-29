#pragma once

#include "AudioFeed.h"
#include "Speech.h"
#include "../Devices/DeviceManager.h"

namespace MakeASound::Speech::Detail
{
// The default input device. Message thread only; `sink` is called there too.
class MicrophoneInput
{
public:
    explicit MicrophoneInput(AudioFeed::Sink sink);
    ~MicrophoneInput();

    MicrophoneInput(const MicrophoneInput&) = delete;
    MicrophoneInput& operator=(const MicrophoneInput&) = delete;

    // On error, nothing is left open and the session is as it was.
    std::optional<Error> start(AudioSessionPolicy policy);

    // Nothing reaches the sink after it returns.
    void stop();

private:
    std::optional<Error> makeRouteCaptureReady(const SessionConfig& session);
    void restoreSession();

    AudioFeed feed;
    DeviceManager devices;

    SessionState previous;
    bool appliedSession = false;
    bool changedCategory = false;
};
} // namespace MakeASound::Speech::Detail
