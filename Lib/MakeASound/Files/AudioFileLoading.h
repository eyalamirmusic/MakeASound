#pragma once

#include "ByteStreams.h"
#include "../Audio/Buffer.h"
#include "../Common/FilePath.h"

#include <cstdint>
#include <limits>
#include <optional>

namespace MakeASound::Files
{
struct LoadedAudio
{
    Buffer audio;
    double sampleRate = 0.0;

    // More than audio holds when a length limit cut it. 0 for audio not from a file.
    std::int64_t numFramesInFile = 0;
};

inline constexpr auto unlimitedSeconds = std::numeric_limits<double>::infinity();

// Every loader allocates; nullopt when there is no audio to decode. The format is
// picked from the bytes: FLAC (only if canLoadFlac()), else WAV, else AIFF. Nothing
// after maxSeconds is decoded or allocated for, but at least one frame is.
std::optional<LoadedAudio> loadAudioFile(ByteSource& source,
                                         double maxSeconds = unlimitedSeconds);
std::optional<LoadedAudio> loadAudioFile(const FilePath& path,
                                         double maxSeconds = unlimitedSeconds);
std::optional<LoadedAudio> loadAudioFile(Span<const std::uint8_t> bytes,
                                         double maxSeconds = unlimitedSeconds);

bool canLoadFlac() noexcept;
} // namespace MakeASound::Files
