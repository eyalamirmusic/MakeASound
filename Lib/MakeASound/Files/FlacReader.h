#pragma once

#include "ByteStreams.h"

#include <cstdint>
#include <memory>

namespace MakeASound::Files
{
// The source must outlive the reader, or the next open(). One thread at a time.
class FlacReader
{
public:
    FlacReader();
    ~FlacReader();

    FlacReader(const FlacReader&) = delete;
    FlacReader& operator=(const FlacReader&) = delete;

    // On false the reader is closed.
    bool open(ByteSource& source);
    bool isOpen() const noexcept;

    int numChannels() const noexcept;
    double sampleRate() const noexcept;
    int bitDepth() const noexcept;
    std::int64_t numFrames() const noexcept;

    // Frames the stream does not decode read as 0; a null channel is skipped.
    bool read(std::int64_t startFrame,
              int numFramesToRead,
              float* const* dest) noexcept;

    // Left-justified: a 16-bit sample s reads as s * 65536.
    bool readInt32(std::int64_t startFrame,
                   int numFramesToRead,
                   std::int32_t* const* dest) noexcept;

private:
    void forget() noexcept;

    struct Decoder;

    std::unique_ptr<Decoder> decoder;
    int channels = 0;
    double rate = 0.0;
    int bits = 0;
    std::int64_t frames = 0;
};
} // namespace MakeASound::Files
