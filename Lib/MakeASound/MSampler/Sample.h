#pragma once

#include "MessageThreadPtr.h"
#include "../Audio/Buffer.h"

#include <memory>

namespace MakeASound::MSampler
{

class Sample;

// How every Sample is held. It is a plain shared_ptr, but every Sample is made by
// makeSample() through makeMessageThreadPtr(), so the audio thread can copy and
// drop one freely: the reaper keeps the last reference, and frees the sample on
// the message thread once nobody else holds it.
using SamplePtr = std::shared_ptr<const Sample>;

// A shared sample over the audio, or null for an empty buffer or a rate <= 0.
// Message thread (it registers the sample with the reaper, which locks and
// allocates).
SamplePtr makeSample(Buffer audio, double sampleRate);

// Decoded PCM audio, planar float, at the rate it was recorded at. Immutable once
// made: a Mixer reads it on the audio thread while the game holds it, so nothing
// may write to it after construction.
class Sample
{
public:
    // Only makeSample() can make a Key, so every Sample is reaper-tracked.
    class Key
    {
        Key() = default;
        friend SamplePtr makeSample(Buffer audio, double sampleRate);
    };

    // Takes the audio: an owning buffer is moved in, a referring one is copied,
    // so the sample never points at memory someone else frees.
    Sample(Key, Buffer audioToUse, double sampleRateToUse);

    Sample(const Sample&) = delete;
    Sample& operator=(const Sample&) = delete;

    const Buffer& getAudio() const noexcept { return audio; }
    int getNumChannels() const noexcept { return audio.getNumChannels(); }
    int getNumFrames() const noexcept { return audio.getNumSamples(); }
    double getSampleRate() const noexcept { return sampleRate; }
    bool isEmpty() const noexcept { return audio.isEmpty() || sampleRate <= 0.0; }

    // The length in seconds at its own rate.
    double getLengthSeconds() const noexcept;

    ConstChannel getChannel(int channel) const noexcept
    {
        return audio.getChannel(channel);
    }

private:
    Buffer audio;
    double sampleRate = 0.0;
};

} // namespace MakeASound::MSampler
