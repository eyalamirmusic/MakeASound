#pragma once

#include "../Audio/Buffer.h"
#include "../Common/Common.h"

#include <functional>

namespace MakeASound::Speech
{
class Recognizer;

// Audio thread to Recognizer, as mono. Lives on the message thread; one pusher.
class AudioFeed
{
public:
    // Called on the message thread, with mono samples.
    using Sink = std::function<void(
        const float* samples, int numFrames, int numChannels, double sampleRate)>;

    static constexpr int flushIntervalMs = 20;
    static constexpr int blockFrames = 256;
    static constexpr int queueBlocks = 128;

    // `recognizer` must outlive the feed.
    explicit AudioFeed(Recognizer& recognizer);

    explicit AudioFeed(Sink sinkToUse);
    ~AudioFeed();

    AudioFeed(const AudioFeed&) = delete;
    AudioFeed& operator=(const AudioFeed&) = delete;

    // Audio thread. Drops what does not fit in the queue.
    void push(const Buffer& input, int sampleRate) noexcept;

    // Message thread. A timer calls it every flushIntervalMs.
    void flush();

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
