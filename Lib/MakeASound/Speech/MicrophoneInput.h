#pragma once

#include "AudioFeed.h"
#include "Speech.h"
#include "../Devices/DeviceManager.h"

namespace MakeASound::Speech::Detail
{
// AudioInput::Microphone, for a backend that takes audio blocks: the default input
// device on a DeviceManager of its own, opened in the session the policy allows
// (see AudioSessionPolicy), its blocks handed to `sink` on the message thread
// through an AudioFeed. Use it on the message thread.
class MicrophoneInput
{
public:
    explicit MicrophoneInput(AudioFeed::Sink sink);
    ~MicrophoneInput();

    MicrophoneInput(const MicrophoneInput&) = delete;
    MicrophoneInput& operator=(const MicrophoneInput&) = delete;

    // Opens the stream. The error says why not, with nothing left open and the
    // session as it was.
    std::optional<Error> start(AudioSessionPolicy policy);

    // Closes the stream, hands what it heard last to the sink, and puts the
    // session back. Nothing reaches the sink after it returns.
    void stop();

private:
    void restoreSession();

    AudioFeed feed;
    DeviceManager devices;

    SessionState previous;
    bool appliedSession = false;
    bool changedCategory = false;
};
} // namespace MakeASound::Speech::Detail
