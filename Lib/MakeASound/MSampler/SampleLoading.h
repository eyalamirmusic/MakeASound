#pragma once

#include "Sample.h"
#include "../Files/ByteStreams.h"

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

// AIFF and AIFF-C, through Files::AiffReader.
SamplePtr loadAiff(Files::ByteSource& source);
SamplePtr loadAiff(Span<const std::uint8_t> bytes);

// Tries WAV, then AIFF.
SamplePtr loadAudioFile(Span<const std::uint8_t> bytes);

} // namespace MakeASound::MSampler
