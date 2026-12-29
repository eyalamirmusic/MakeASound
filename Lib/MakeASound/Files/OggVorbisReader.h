#pragma once

#include "ByteStreams.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace MakeASound::Files
{
// Copies the file at open(), so the source need not outlive the reader.
class OggVorbisReader
{
public:
    OggVorbisReader();
    ~OggVorbisReader();

    OggVorbisReader(const OggVorbisReader&) = delete;
    OggVorbisReader& operator=(const OggVorbisReader&) = delete;

    // On false the reader is closed.
    bool open(ByteSource& source);
    bool isOpen() const noexcept;

    int numChannels() const noexcept;
    double sampleRate() const noexcept;
    std::int64_t numFrames() const noexcept;

    // Frames the stream does not decode read as 0; a null channel is skipped.
    bool read(std::int64_t startFrame,
              int numFramesToRead,
              float* const* dest) noexcept;

private:
    void forget() noexcept;

    struct Decoder;

    std::unique_ptr<Decoder> decoder;
    std::vector<std::uint8_t> bytes;
    std::vector<float> scratch;
    std::vector<float*> pointers;
    int channels = 0;
    double rate = 0.0;
    std::int64_t frames = 0;

    static constexpr std::int64_t mustSeek = -1;
    std::int64_t position = 0;
};
} // namespace MakeASound::Files
