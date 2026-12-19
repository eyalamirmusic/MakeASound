#pragma once

#include "ByteStreams.h"

#include <cstdint>
#include <vector>

namespace MakeASound::Files::Detail
{
// Fewer than count bytes if the source ends first.
std::vector<std::uint8_t>
    readChunkBytes(ByteSource& source, std::int64_t offset, std::int64_t count);

// Never past the source; a form size of 0 means the whole source.
std::int64_t walkLimit(std::uint64_t formSize, std::int64_t sourceSize) noexcept;

enum class Encoding
{
    unsigned8,
    signed8,
    int16LE,
    int16BE,
    int24LE,
    int24BE,
    int32LE,
    int32BE,
    float32LE,
    float32BE,
    float64LE,
    float64BE
};

int bytesPerSample(Encoding encoding) noexcept;

struct FrameLayout
{
    ByteSource* source = nullptr;
    std::int64_t dataOffset = 0;
    std::int64_t numFrames = 0;
    int numChannels = 0;
    Encoding encoding = Encoding::int16LE;
};

// Allocate at open(), so readFrames never does.
std::vector<std::uint8_t> makeReadScratch(int numChannels, Encoding encoding);

// Frames the source does not supply read as 0; a null channel is skipped.
void readFrames(const FrameLayout& layout,
                Span<std::uint8_t> scratch,
                std::int64_t startFrame,
                int numFramesToRead,
                float* const* dest) noexcept;

void readFrames(const FrameLayout& layout,
                Span<std::uint8_t> scratch,
                std::int64_t startFrame,
                int numFramesToRead,
                std::int32_t* const* dest) noexcept;
} // namespace MakeASound::Files::Detail
