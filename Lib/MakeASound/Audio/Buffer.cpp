#include "Buffer.h"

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

} // namespace MakeASound
