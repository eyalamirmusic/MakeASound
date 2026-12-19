#pragma once

#include "Channel.h"

#include <algorithm>

namespace MakeASound
{

// Planar float samples, owned or referred to. Copy with copyOf() or getSubBuffer(0).
class Buffer
{
public:
    template <typename T>
    class ChannelIterator;

    using Iterator = ChannelIterator<float>;
    using ConstIterator = ChannelIterator<const float>;

    Buffer() noexcept = default;

    // Owning, zeroed.
    Buffer(int numChannelsToUse, int numSamplesToUse);

    // Referring; the table must outlive the buffer.
    Buffer(float* const* channelsToUse,
           int numChannelsToUse,
           int numSamplesToUse,
           int startSampleToUse = 0) noexcept
        : channels(channelsToUse)
        , startSample(startSampleToUse)
        , numChannels(numChannelsToUse)
        , numSamples(numSamplesToUse)
    {
    }

    Buffer(Buffer&& other) noexcept { moveFrom(other); }

    Buffer& operator=(Buffer&& other) noexcept
    {
        if (this != &other)
            moveFrom(other);

        return *this;
    }

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    static Buffer copyOf(const Buffer& source);

    // Owning and zeroed. Allocation-free when no larger than an earlier size.
    void setSize(int numChannelsToUse, int numSamplesToUse);

    // Drops owned storage and refers instead.
    void referTo(float* const* channelsToUse,
                 int numChannelsToUse,
                 int numSamplesToUse,
                 int startSampleToUse = 0) noexcept;

    bool isOwning() const noexcept { return owning; }
    bool isEmpty() const noexcept { return numChannels <= 0 || numSamples <= 0; }
    int getNumChannels() const noexcept { return numChannels; }
    int getNumSamples() const noexcept { return numSamples; }

    Channel getChannel(int channel) noexcept
    {
        return {channels[channel] + startSample, numSamples};
    }

    ConstChannel getChannel(int channel) const noexcept
    {
        return {channels[channel] + startSample, numSamples};
    }

    Channel operator[](int channel) noexcept { return getChannel(channel); }

    ConstChannel operator[](int channel) const noexcept
    {
        return getChannel(channel);
    }

    float* getChannelPointer(int channel) noexcept
    {
        return channels[channel] + startSample;
    }

    const float* getChannelPointer(int channel) const noexcept
    {
        return channels[channel] + startSample;
    }

    // Not offset by getStartSample().
    float* const* getChannelPointers() const noexcept { return channels; }
    int getStartSample() const noexcept { return startSample; }

    // Referring, clamped to this buffer's shape.
    Buffer getSubBuffer(int start, int numSamplesToUse) noexcept
    {
        auto first = std::clamp(start, 0, numSamples);
        auto length = std::clamp(numSamplesToUse, 0, numSamples - first);
        return {channels, numChannels, length, startSample + first};
    }

    Buffer getSubBuffer(int start) noexcept
    {
        return getSubBuffer(start, numSamples - start);
    }

    Buffer getChannelSubset(int firstChannel, int numChannelsToUse) noexcept
    {
        auto first = std::clamp(firstChannel, 0, numChannels);
        auto count = std::clamp(numChannelsToUse, 0, numChannels - first);
        return {channels + first, count, numSamples, startSample};
    }

    Buffer getSingleChannel(int channel) noexcept
    {
        return getChannelSubset(channel, 1);
    }

    void clear() noexcept { fill(0.0f); }

    void fill(float value) noexcept
    {
        for (auto channel: *this)
            channel.fill(value);
    }

    // Only the channels and samples both buffers have.
    void copyFrom(const Buffer& other) noexcept
    {
        forEachSharedChannel(
            other,
            [](Channel target, ConstChannel source, int count)
            { std::copy_n(source.begin(), count, target.begin()); });
    }

    void addFrom(const Buffer& other, float gain = 1.0f) noexcept
    {
        forEachSharedChannel(other,
                             [gain](Channel target, ConstChannel source, int count)
                             {
                                 for (auto i = 0; i < count; ++i)
                                     target[i] += source[i] * gain;
                             });
    }

    void applyGain(float gain) noexcept
    {
        for (auto channel: *this)
            for (auto& sample: channel)
                sample *= gain;
    }

    Iterator begin() noexcept { return {channels, startSample, numSamples, 0}; }

    Iterator end() noexcept
    {
        return {channels, startSample, numSamples, numChannels};
    }

    ConstIterator begin() const noexcept
    {
        return {channels, startSample, numSamples, 0};
    }

    ConstIterator end() const noexcept
    {
        return {channels, startSample, numSamples, numChannels};
    }

    // Holds the shape by value, so it stays valid after its Buffer is gone.
    template <typename T>
    class ChannelIterator
    {
    public:
        ChannelIterator(T* const* channelsToUse,
                        int startSampleToUse,
                        int numSamplesToUse,
                        int channelToUse) noexcept
            : channels(channelsToUse)
            , startSample(startSampleToUse)
            , numSamples(numSamplesToUse)
            , channel(channelToUse)
        {
        }

        Span<T> operator*() const noexcept
        {
            return {channels[channel] + startSample, numSamples};
        }

        ChannelIterator& operator++() noexcept
        {
            ++channel;
            return *this;
        }

        bool operator==(const ChannelIterator& other) const noexcept
        {
            return channel == other.channel;
        }

        bool operator!=(const ChannelIterator& other) const noexcept
        {
            return channel != other.channel;
        }

    private:
        T* const* channels;
        int startSample;
        int numSamples;
        int channel;
    };

private:
    void moveFrom(Buffer& other) noexcept;
    void releaseStorage() noexcept;

    template <typename Operation>
    void forEachSharedChannel(const Buffer& other, Operation operation) noexcept
    {
        auto count = std::min(numChannels, other.numChannels);
        auto length = std::min(numSamples, other.numSamples);

        for (auto channel = 0; channel < count; ++channel)
            operation(getChannel(channel), other.getChannel(channel), length);
    }

    float* const* channels = nullptr;
    int startSample = 0;
    int numChannels = 0;
    int numSamples = 0;

    Vector<float> samples;
    Vector<float*> table;
    bool owning = false;
};

// A referring Buffer reachable only as const; the table must outlive it.
class ReadOnlyBuffer
{
public:
    ReadOnlyBuffer(const float* const* channelsToUse,
                   int numChannelsToUse,
                   int numSamplesToUse,
                   int startSampleToUse = 0) noexcept
        : buffer(const_cast<float* const*>(channelsToUse),
                 numChannelsToUse,
                 numSamplesToUse,
                 startSampleToUse)
    {
    }

    const Buffer& get() const noexcept { return buffer; }
    operator const Buffer&() const noexcept { return buffer; }

private:
    Buffer buffer;
};

// Skips a null table or channel.
inline void
    clearChannels(float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr)
        return;

    for (auto ch = 0; ch < numChannels; ++ch)
        if (auto* channel = channels[ch])
            std::fill_n(channel, std::max(0, numSamples), 0.f);
}

} // namespace MakeASound
