#pragma once

#include "Channel.h"

#include <algorithm>
#include <type_traits>

namespace MakeASound
{

// Planar samples, owned or referred to. Copy with copyOf() or getSubBuffer(0).
template <typename Sample>
class SampleBuffer
{
    static_assert(std::is_same_v<Sample, float> || std::is_same_v<Sample, double>,
                  "SampleBuffer holds float or double samples");

public:
    template <typename T>
    class ChannelIterator;

    using Iterator = ChannelIterator<Sample>;
    using ConstIterator = ChannelIterator<const Sample>;

    SampleBuffer() noexcept = default;

    // Owning, zeroed.
    SampleBuffer(int numChannelsToUse, int numSamplesToUse);

    // Referring; the table must outlive the buffer.
    SampleBuffer(Sample* const* channelsToUse,
                 int numChannelsToUse,
                 int numSamplesToUse,
                 int startSampleToUse = 0) noexcept
        : channels(channelsToUse)
        , startSample(startSampleToUse)
        , numChannels(numChannelsToUse)
        , numSamples(numSamplesToUse)
    {
    }

    SampleBuffer(SampleBuffer&& other) noexcept { moveFrom(other); }

    SampleBuffer& operator=(SampleBuffer&& other) noexcept
    {
        if (this != &other)
            moveFrom(other);

        return *this;
    }

    SampleBuffer(const SampleBuffer&) = delete;
    SampleBuffer& operator=(const SampleBuffer&) = delete;

    static SampleBuffer copyOf(const SampleBuffer& source);

    // Owning and zeroed. Allocation-free when no larger than an earlier size.
    void setSize(int numChannelsToUse, int numSamplesToUse);

    // Drops owned storage and refers instead.
    void referTo(Sample* const* channelsToUse,
                 int numChannelsToUse,
                 int numSamplesToUse,
                 int startSampleToUse = 0) noexcept;

    bool isOwning() const noexcept { return owning; }
    bool isEmpty() const noexcept { return numChannels <= 0 || numSamples <= 0; }
    int getNumChannels() const noexcept { return numChannels; }
    int getNumSamples() const noexcept { return numSamples; }

    Span<Sample> getChannel(int channel) noexcept
    {
        return {channels[channel] + startSample, numSamples};
    }

    Span<const Sample> getChannel(int channel) const noexcept
    {
        return {channels[channel] + startSample, numSamples};
    }

    Span<Sample> operator[](int channel) noexcept { return getChannel(channel); }

    Span<const Sample> operator[](int channel) const noexcept
    {
        return getChannel(channel);
    }

    Sample* getChannelPointer(int channel) noexcept
    {
        return channels[channel] + startSample;
    }

    const Sample* getChannelPointer(int channel) const noexcept
    {
        return channels[channel] + startSample;
    }

    // Not offset by getStartSample().
    Sample* const* getChannelPointers() const noexcept { return channels; }
    int getStartSample() const noexcept { return startSample; }

    // Referring, clamped to this buffer's shape.
    SampleBuffer getSubBuffer(int start, int numSamplesToUse) noexcept
    {
        auto first = std::clamp(start, 0, numSamples);
        auto length = std::clamp(numSamplesToUse, 0, numSamples - first);
        return {channels, numChannels, length, startSample + first};
    }

    SampleBuffer getSubBuffer(int start) noexcept
    {
        return getSubBuffer(start, numSamples - start);
    }

    SampleBuffer getChannelSubset(int firstChannel, int numChannelsToUse) noexcept
    {
        auto first = std::clamp(firstChannel, 0, numChannels);
        auto count = std::clamp(numChannelsToUse, 0, numChannels - first);
        return {channels + first, count, numSamples, startSample};
    }

    SampleBuffer getSingleChannel(int channel) noexcept
    {
        return getChannelSubset(channel, 1);
    }

    void clear() noexcept { fill(Sample {0}); }

    void fill(Sample value) noexcept
    {
        for (auto channel: *this)
            channel.fill(value);
    }

    // Only the channels and samples both buffers have.
    void copyFrom(const SampleBuffer& other) noexcept
    {
        forEachSharedChannel(
            other,
            [](Span<Sample> target, Span<const Sample> source, int count)
            { std::copy_n(source.begin(), count, target.begin()); });
    }

    void addFrom(const SampleBuffer& other, Sample gain = Sample {1}) noexcept
    {
        forEachSharedChannel(
            other,
            [gain](Span<Sample> target, Span<const Sample> source, int count)
            {
                for (auto i = 0; i < count; ++i)
                    target[i] += source[i] * gain;
            });
    }

    void applyGain(Sample gain) noexcept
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

    // Holds the shape by value, so it stays valid after its buffer is gone.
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
    void moveFrom(SampleBuffer& other) noexcept;
    void releaseStorage() noexcept;

    template <typename Operation>
    void forEachSharedChannel(const SampleBuffer& other,
                              Operation operation) noexcept
    {
        auto count = std::min(numChannels, other.numChannels);
        auto length = std::min(numSamples, other.numSamples);

        for (auto channel = 0; channel < count; ++channel)
            operation(getChannel(channel), other.getChannel(channel), length);
    }

    Sample* const* channels = nullptr;
    int startSample = 0;
    int numChannels = 0;
    int numSamples = 0;

    Vector<Sample> samples;
    Vector<Sample*> table;
    bool owning = false;
};

extern template class SampleBuffer<float>;
extern template class SampleBuffer<double>;

using Buffer = SampleBuffer<float>;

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
