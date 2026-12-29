#pragma once

#include "Sample.h"
#include "../Files/ByteStreams.h"

#include <cstddef>
#include <cstdint>

namespace MakeASound::MSampler
{

// Every loader: game thread (it allocates); null when the bytes do not decode.
SamplePtr loadWav(Files::ByteSource& source);
SamplePtr loadWav(Span<const std::uint8_t> bytes);
SamplePtr loadWav(const void* data, std::size_t size);

SamplePtr loadAiff(Files::ByteSource& source);
SamplePtr loadAiff(Span<const std::uint8_t> bytes);
SamplePtr loadAiff(const void* data, std::size_t size);

// Always null unless canLoadOggVorbis().
SamplePtr loadOggVorbis(Files::ByteSource& source);
SamplePtr loadOggVorbis(Span<const std::uint8_t> bytes);
SamplePtr loadOggVorbis(const void* data, std::size_t size);

bool canLoadOggVorbis() noexcept;

// Always null unless canLoadFlac().
SamplePtr loadFlac(Files::ByteSource& source);
SamplePtr loadFlac(Span<const std::uint8_t> bytes);
SamplePtr loadFlac(const void* data, std::size_t size);

bool canLoadFlac() noexcept;

// Picks the format from the bytes: Ogg Vorbis, else FLAC, else WAV, else AIFF.
SamplePtr loadAudioFile(Span<const std::uint8_t> bytes);
SamplePtr loadAudioFile(const void* data, std::size_t size);

} // namespace MakeASound::MSampler
