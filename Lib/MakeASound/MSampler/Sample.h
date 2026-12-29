#pragma once

#include "MessageThreadPtr.h"
#include "../Audio/Buffer.h"

#include <memory>

namespace MakeASound::MSampler
{

class Sample;

// The audio thread may copy and drop one; it is freed on the message thread.
using SamplePtr = std::shared_ptr<const Sample>;

// Message thread. Null for an empty buffer or a rate <= 0.
SamplePtr makeSample(Buffer audio, double sampleRate);

// Immutable decoded audio, planar float, at its recorded rate.
class Sample
{
public:
    class Key
    {
        Key() = default;
        friend SamplePtr makeSample(Buffer audio, double sampleRate);
    };

    // Copies a referring buffer.
    Sample(Key, Buffer audioToUse, double sampleRateToUse);

    Sample(const Sample&) = delete;
    Sample& operator=(const Sample&) = delete;

    const Buffer& getAudio() const noexcept { return audio; }
    int getNumChannels() const noexcept { return audio.getNumChannels(); }
    int getNumFrames() const noexcept { return audio.getNumSamples(); }
    double getSampleRate() const noexcept { return sampleRate; }
    bool isEmpty() const noexcept { return audio.isEmpty() || sampleRate <= 0.0; }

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
