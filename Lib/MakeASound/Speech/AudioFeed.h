#pragma once

#include "../Audio/Buffer.h"
#include "../Common/Common.h"

#include <functional>

namespace MakeASound::Speech
{
class Recognizer;

// Audio from an audio callback to a Recognizer, without the callback locking or
// allocating: push() mixes a block down to mono into a lock-free queue, and a
// message-thread timer hands what arrived to the recognizer's appendAudio. It is
// how an app that already runs a stream with an input side (a DeviceManager, an
// Engine, a plugin's process) recognizes what that stream hears, with
// AudioInput::AppProvided, and what AudioInput::Microphone runs on as well.
//
// Construct and destroy it on the message thread. One thread pushes.
class AudioFeed
{
public:
    // Mono samples at one rate, as appendAudio takes them.
    using Sink = std::function<void(
        const float* samples, int numFrames, int numChannels, double sampleRate)>;

    // How often the timer hands queued audio over, and how much the queue holds:
    // 128 blocks of 256 frames, about 0.7 seconds at 48 kHz, so a message thread
    // busy for a while drops nothing.
    static constexpr int flushIntervalMs = 20;
    static constexpr int blockFrames = 256;
    static constexpr int queueBlocks = 128;

    // To `recognizer`'s appendAudio, which must outlive the feed.
    explicit AudioFeed(Recognizer& recognizer);

    explicit AudioFeed(Sink sinkToUse);
    ~AudioFeed();

    AudioFeed(const AudioFeed&) = delete;
    AudioFeed& operator=(const AudioFeed&) = delete;

    // On the audio thread: every channel of `input`, averaged to one, at
    // `sampleRate`. What the queue has no room for is dropped and counted; an
    // empty buffer or a rate that is not positive is ignored.
    void push(const Buffer& input, int sampleRate) noexcept;

    // On the message thread: hands everything queued so far to the sink, in order,
    // consecutive blocks at one rate as one call. The timer calls it; call it
    // yourself to hand audio over sooner, or before destroying the feed.
    void flush();

    // Frames push() dropped since construction because the queue was full.
    int getDroppedFrames() const noexcept;

private:
    struct Queue;
    struct Poller;

    Sink sink;
    OwningPointer<Queue> queue;
    Vector<float> scratch;
    OwningPointer<Poller> poller;
};
} // namespace MakeASound::Speech
