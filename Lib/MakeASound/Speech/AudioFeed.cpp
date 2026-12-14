#include "AudioFeed.h"
#include "Speech.h"
#include "../Realtime/SPSCQueue.h"

#include <eacp/Core/Threads/Timer.h>

#include <algorithm>
#include <array>
#include <atomic>

namespace MakeASound::Speech
{
namespace
{
// One mono block as it crosses from the audio thread, copied whole into its slot.
struct FeedBlock
{
    std::array<float, AudioFeed::blockFrames> samples {};
    int numFrames = 0;
    int sampleRate = 0;
};
} // namespace

struct AudioFeed::Queue
{
    SPSCQueue<FeedBlock, queueBlocks> blocks;
    std::atomic<int> droppedFrames {0};
};

// The message-thread timer behind the automatic flush(), kept out of the header
// so no eacp type reaches it.
struct AudioFeed::Poller
{
    explicit Poller(AudioFeed& feed)
        : timer([&feed] { feed.flush(); }, eacp::Time::MS {flushIntervalMs})
    {
    }

    eacp::Threads::Timer timer;
};

AudioFeed::AudioFeed(Recognizer& recognizer)
    : AudioFeed(
        [&recognizer](const float* samples,
                      int numFrames,
                      int numChannels,
                      double sampleRate)
        { recognizer.appendAudio(samples, numFrames, numChannels, sampleRate); })
{
}

AudioFeed::AudioFeed(Sink sinkToUse)
    : sink(std::move(sinkToUse))
    , queue(EA::makeOwned<Queue>())
    , poller(EA::makeOwned<Poller>(*this))
{
    scratch.reserve(queueBlocks * blockFrames);
}

AudioFeed::~AudioFeed()
{
    poller.reset();
}

void AudioFeed::push(const Buffer& input, int sampleRate) noexcept
{
    auto numChannels = input.getNumChannels();
    auto numFrames = input.getNumSamples();

    if (input.isEmpty() || sampleRate <= 0)
        return;

    auto scale = 1.f / static_cast<float>(numChannels);
    auto block = FeedBlock {};
    block.sampleRate = sampleRate;

    for (auto start = 0; start < numFrames; start += blockFrames)
    {
        block.numFrames = std::min(blockFrames, numFrames - start);

        for (auto frame = 0; frame < block.numFrames; ++frame)
        {
            auto sum = 0.f;

            for (auto channel = 0; channel < numChannels; ++channel)
                sum += input.getChannelPointer(channel)[start + frame];

            block.samples[static_cast<size_t>(frame)] = sum * scale;
        }

        if (!queue->blocks.push(block))
            queue->droppedFrames.fetch_add(block.numFrames);
    }
}

void AudioFeed::flush()
{
    auto block = FeedBlock {};
    auto rate = 0;

    auto handOver = [this, &rate]
    {
        if (!scratch.empty() && rate > 0)
            sink(scratch.data(), scratch.size(), 1, static_cast<double>(rate));

        scratch.clear();
    };

    while (queue->blocks.pop(block))
    {
        if (block.sampleRate != rate)
        {
            handOver();
            rate = block.sampleRate;
        }

        for (auto frame = 0; frame < block.numFrames; ++frame)
            scratch.add(block.samples[static_cast<size_t>(frame)]);
    }

    handOver();
}

int AudioFeed::getDroppedFrames() const noexcept
{
    return queue->droppedFrames.load();
}
} // namespace MakeASound::Speech
