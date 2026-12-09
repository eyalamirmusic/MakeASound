#pragma once

// Internal to MSampler: the decoding every loader shares, here so the Ogg Vorbis
// loader, in a TU of its own (SampleLoadingOggVorbis-On.cpp), shares it too.

#include "Sample.h"
#include "../Files/ByteStreams.h"
#include "../Files/MemoryStreams.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace MakeASound::MSampler::Decoding
{
// Every reader shares the shape: open, the format, then read(start, count, dest).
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
inline Span<const std::uint8_t> viewBytes(const void* data, std::size_t size) noexcept
{
    if (data == nullptr
        || size > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {};

    return {static_cast<const std::uint8_t*>(data), static_cast<int>(size)};
}
} // namespace MakeASound::MSampler::Decoding
