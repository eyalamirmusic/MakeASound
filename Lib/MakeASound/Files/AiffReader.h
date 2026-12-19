#pragma once

#include "ByteStreams.h"

#include <cstdint>
#include <vector>

namespace MakeASound::Files
{
// The source must outlive the reader, or the next open(). One thread at a time.
class AiffReader
{
public:
    AiffReader() = default;

    AiffReader(const AiffReader&) = delete;
    AiffReader& operator=(const AiffReader&) = delete;

    // On false the reader is closed.
    bool open(ByteSource& source);
    bool isOpen() const noexcept;

    int numChannels() const noexcept;
    double sampleRate() const noexcept;
    int bitDepth() const noexcept;
    bool isFloat() const noexcept;
    std::int64_t numFrames() const noexcept;

    // Frames outside the file read as 0; a null channel is skipped.
    bool read(std::int64_t startFrame,
              int numFramesToRead,
              float* const* dest) noexcept;
    bool readInt32(std::int64_t startFrame,
                   int numFramesToRead,
                   std::int32_t* const* dest) noexcept;

private:
    void forget() noexcept;

    ByteSource* source = nullptr;
    int channels = 0;
    double rate = 0.0;
    int bits = 0;
    bool floatingPoint = false;
    bool littleEndian = false;
    std::int64_t frames = 0;
    std::int64_t dataOffset = 0;
    std::vector<std::uint8_t> scratch;
};
} // namespace MakeASound::Files
