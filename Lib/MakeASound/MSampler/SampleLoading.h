#pragma once

#include "Sample.h"
#include "../Files/ByteStreams.h"

#include <cstddef>
#include <cstdint>

namespace MakeASound::MSampler
{

// Decodes a whole WAV file (anything Files::WavReader reads: PCM 8 to 32 bits,
// float 32 and 64, RIFF or RF64) into a Sample at the file's own rate. Null when
// the bytes are not a WAV the reader decodes, or hold no frames. Allocates: call
// it from the game thread, at load time.
SamplePtr loadWav(Files::ByteSource& source);

// The same over bytes in memory (an embedded asset), viewed without copying.
SamplePtr loadWav(Span<const std::uint8_t> bytes);

// The same over a pointer and a byte count, the shape an embedded resource comes
// in (ResEmbed's data and size), so it needs no Span spelled out. Null for a null
// pointer or a size past what a Span holds (INT_MAX bytes).
SamplePtr loadWav(const void* data, std::size_t size);

// AIFF and AIFF-C, through Files::AiffReader.
SamplePtr loadAiff(Files::ByteSource& source);
SamplePtr loadAiff(Span<const std::uint8_t> bytes);
SamplePtr loadAiff(const void* data, std::size_t size);

// Ogg Vorbis, through Files::OggVorbisReader, built only with
// MAKEASOUND_BUILD_OGG_VORBIS. Without it these are declared all the same and
// always load nothing (null); canLoadOggVorbis() tells which build this is.
SamplePtr loadOggVorbis(Files::ByteSource& source);
SamplePtr loadOggVorbis(Span<const std::uint8_t> bytes);
SamplePtr loadOggVorbis(const void* data, std::size_t size);

// True when this build decodes Ogg Vorbis (MAKEASOUND_BUILD_OGG_VORBIS).
bool canLoadOggVorbis() noexcept;

// Ogg Vorbis when the bytes start with an Ogg page ("OggS"), whatever the file's
// name says; otherwise WAV, then AIFF.
SamplePtr loadAudioFile(Span<const std::uint8_t> bytes);
SamplePtr loadAudioFile(const void* data, std::size_t size);

} // namespace MakeASound::MSampler
