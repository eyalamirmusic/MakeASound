#include "SampleLoading.h"
#include "../Files/AiffReader.h"
#include "../Files/MemoryStreams.h"
#include "../Files/WavReader.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace MakeASound::MSampler
{

namespace
{
// Both readers share the shape: open, the format, then read(start, count, dest).
template <typename Reader>
SamplePtr decode(Files::ByteSource& source)
{
    auto reader = Reader();

    if (!reader.open(source))
        return nullptr;

    auto channels = reader.numChannels();
    auto frames = reader.numFrames();
    auto rate = reader.sampleRate();

    if (channels <= 0 || frames <= 0 || rate <= 0.0
        || frames > std::numeric_limits<int>::max())
        return nullptr;

    auto numFrames = static_cast<int>(frames);
    auto audio = Buffer(channels, numFrames);

    // In blocks, so a long file is not read through one giant scratch buffer.
    constexpr auto blockFrames = 65536;
    auto pointers = std::vector<float*>(static_cast<std::size_t>(channels));

    for (auto start = 0; start < numFrames; start += blockFrames)
    {
        auto count = std::min(blockFrames, numFrames - start);

        for (auto channel = 0; channel < channels; ++channel)
            pointers[static_cast<std::size_t>(channel)] =
                audio.getChannelPointer(channel) + start;

        if (!reader.read(start, count, pointers.data()))
            return nullptr;
    }

    return makeSample(std::move(audio), rate);
}

template <typename Reader>
SamplePtr decodeBytes(Span<const std::uint8_t> bytes)
{
    auto source = Files::MemorySource(bytes);
    return decode<Reader>(source);
}

// A pointer and a count as the Span the loaders take; empty for a null pointer or
// a count no Span can hold, which every loader turns down.
Span<const std::uint8_t> viewBytes(const void* data, std::size_t size) noexcept
{
    if (data == nullptr
        || size > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {};

    return {static_cast<const std::uint8_t*>(data), static_cast<int>(size)};
}
} // namespace

SamplePtr loadWav(Files::ByteSource& source)
{
    return decode<Files::WavReader>(source);
}

SamplePtr loadWav(Span<const std::uint8_t> bytes)
{
    return decodeBytes<Files::WavReader>(bytes);
}

SamplePtr loadWav(const void* data, std::size_t size)
{
    return loadWav(viewBytes(data, size));
}

SamplePtr loadAiff(Files::ByteSource& source)
{
    return decode<Files::AiffReader>(source);
}

SamplePtr loadAiff(Span<const std::uint8_t> bytes)
{
    return decodeBytes<Files::AiffReader>(bytes);
}

SamplePtr loadAiff(const void* data, std::size_t size)
{
    return loadAiff(viewBytes(data, size));
}

SamplePtr loadAudioFile(Span<const std::uint8_t> bytes)
{
    if (auto sample = loadWav(bytes))
        return sample;

    return loadAiff(bytes);
}

SamplePtr loadAudioFile(const void* data, std::size_t size)
{
    return loadAudioFile(viewBytes(data, size));
}

} // namespace MakeASound::MSampler
