#include "Buffer.h"

#include <ESIMD/ESIMD.h>

#include <cstring>

namespace MakeASound
{
namespace
{
constexpr auto channelAlignmentBytes = 64;

template <typename Sample>
int alignedStride(int numSamples) noexcept
{
    constexpr auto samplesPerAlignment =
        channelAlignmentBytes / static_cast<int>(sizeof(Sample));

    return (numSamples + samplesPerAlignment - 1) / samplesPerAlignment
           * samplesPerAlignment;
}

std::size_t sampleBytes(int count, std::size_t bytesPerSample) noexcept
{
    return static_cast<std::size_t>(count) * bytesPerSample;
}

template <typename Sample>
void clearSamples(Sample* target, int count) noexcept
{
    if (count > 0)
        std::memset(target, 0, sampleBytes(count, sizeof(Sample)));
}

template <typename Sample>
void copySamples(const Sample* source, Sample* target, int count) noexcept
{
    if (count > 0)
        std::memmove(target, source, sampleBytes(count, sizeof(Sample)));
}

void scaleSamples(float* samples, float gain, int count) noexcept
{
    esimd::multiplyByScalar(samples, gain, samples, count);
}

void scaleSamples(double* samples, double gain, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
        samples[i] *= gain;
}

void addSamples(const float* source, float gain, float* target, int count) noexcept
{
    if (gain == 1.f)
        esimd::add(target, source, target, count);
    else
        esimd::multiplyAdd(source, gain, target, target, count);
}

void addSamples(const double* source,
                double gain,
                double* target,
                int count) noexcept
{
    for (auto i = 0; i < count; ++i)
        target[i] += source[i] * gain;
}
} // namespace

template <typename Sample>
SampleBuffer<Sample>::SampleBuffer(int numChannelsToUse, int numSamplesToUse)
{
    setSize(numChannelsToUse, numSamplesToUse);
}

template <typename Sample>
SampleBuffer<Sample> SampleBuffer<Sample>::copyOf(const SampleBuffer& source)
{
    auto copy = SampleBuffer {source.getNumChannels(), source.getNumSamples()};
    copy.copyFrom(source);
    return copy;
}

template <typename Sample>
void SampleBuffer<Sample>::setSize(int numChannelsToUse, int numSamplesToUse)
{
    numChannels = std::max(0, numChannelsToUse);
    numSamples = std::max(0, numSamplesToUse);

    auto stride = alignedStride<Sample>(numSamples);

    samples.resize(numChannels * stride);
    table.resize(numChannels);

    for (auto channel = 0; channel < numChannels; ++channel)
        table[channel] = samples.data() + channel * stride;

    std::fill(samples.begin(), samples.end(), Sample {0});

    channels = table.data();
    startSample = 0;
    owning = true;
}

template <typename Sample>
void SampleBuffer<Sample>::referTo(Sample* const* channelsToUse,
                                   int numChannelsToUse,
                                   int numSamplesToUse,
                                   int startSampleToUse) noexcept
{
    releaseStorage();

    channels = channelsToUse;
    startSample = startSampleToUse;
    numChannels = numChannelsToUse;
    numSamples = numSamplesToUse;
}

template <typename Sample>
void SampleBuffer<Sample>::clear() noexcept
{
    for (auto channel: *this)
        clearSamples(channel.data(), numSamples);
}

template <typename Sample>
void SampleBuffer<Sample>::fill(Sample value) noexcept
{
    for (auto channel: *this)
        channel.fill(value);
}

template <typename Sample>
void SampleBuffer<Sample>::copyFrom(const SampleBuffer& other) noexcept
{
    auto sharedChannels = std::min(numChannels, other.numChannels);
    auto sharedSamples = std::min(numSamples, other.numSamples);

    for (auto channel = 0; channel < sharedChannels; ++channel)
        copySamples(other.getChannelPointer(channel),
                    getChannelPointer(channel),
                    sharedSamples);
}

template <typename Sample>
void SampleBuffer<Sample>::addFrom(const SampleBuffer& other, Sample gain) noexcept
{
    auto sharedChannels = std::min(numChannels, other.numChannels);
    auto sharedSamples = std::min(numSamples, other.numSamples);

    for (auto channel = 0; channel < sharedChannels; ++channel)
        addSamples(other.getChannelPointer(channel),
                   gain,
                   getChannelPointer(channel),
                   sharedSamples);
}

template <typename Sample>
void SampleBuffer<Sample>::applyGain(Sample gain) noexcept
{
    for (auto channel: *this)
        scaleSamples(channel.data(), gain, numSamples);
}

template <typename Sample>
void SampleBuffer<Sample>::moveFrom(SampleBuffer& other) noexcept
{
    releaseStorage();

    samples = std::move(other.samples);
    table = std::move(other.table);
    owning = other.owning;

    channels = owning ? table.data() : other.channels;
    startSample = other.startSample;
    numChannels = other.numChannels;
    numSamples = other.numSamples;

    other.channels = nullptr;
    other.startSample = 0;
    other.numChannels = 0;
    other.numSamples = 0;
    other.owning = false;
}

template <typename Sample>
void SampleBuffer<Sample>::releaseStorage() noexcept
{
    if (!owning)
        return;

    samples = Vector<Sample> {};
    table = Vector<Sample*> {};
    owning = false;
}

template class SampleBuffer<float>;
template class SampleBuffer<double>;

void clearChannels(float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr)
        return;

    for (auto ch = 0; ch < numChannels; ++ch)
        if (auto* channel = channels[ch])
            clearSamples(channel, numSamples);
}

} // namespace MakeASound
