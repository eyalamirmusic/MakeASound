#pragma once

#include "Sample.h"
#include "../Files/AudioFileDecoding.h"
#include "../Files/MemoryStreams.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace MakeASound::MSampler::Decoding
{
inline SamplePtr toSample(std::optional<Files::LoadedAudio> loaded)
{
    if (!loaded)
        return nullptr;

    return makeSample(std::move(loaded->audio), loaded->sampleRate);
}

template <typename Reader>
SamplePtr decode(Files::ByteSource& source)
{
    return toSample(Files::Detail::decodeFile<Reader>(source));
}

template <typename Reader>
SamplePtr decodeBytes(Span<const std::uint8_t> bytes)
{
    auto source = Files::MemorySource(bytes);
    return decode<Reader>(source);
}

// Empty for a null pointer or a size over INT_MAX.
inline Span<const std::uint8_t> viewBytes(const void* data, std::size_t size) noexcept
{
    if (data == nullptr
        || size > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {};

    return {static_cast<const std::uint8_t*>(data), static_cast<int>(size)};
}
} // namespace MakeASound::MSampler::Decoding
