#pragma once

#include "BitDepth.h"
#include "ByteStreams.h"
#include "Metadata.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace MakeASound::Files
{
struct WavWriterOptions
{
    double sampleRate = 44100.0; // stored as its integer part
    int numChannels = 2;
    BitDepth bitDepth = BitDepth::pcm24;

    Metadata metadata;

    // Without it a file cannot grow past 4 GB.
    bool headerPadding = true;

    // Otherwise finish() writes the metadata after the data.
    bool metadataBeforeData = true;

    // Unset picks a mask for 3 to 8 channels; 0 means the plain format chunk.
    std::optional<std::uint32_t> channelMask;

    bool alwaysRF64 = false;
};

// The sink must outlive the writer, or its finish().
class WavWriter
{
public:
    WavWriter() = default;

    // Finishes an open file; call finish() to see the result.
    ~WavWriter();

    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;

    bool open(ByteSink& sink, const WavWriterOptions& options);
    bool isOpen() const noexcept;

    // A null channel writes silence.
    bool write(const float* const* channels, int numFramesToWrite);
    bool writeInt32(const std::int32_t* const* channels, int numFramesToWrite);

    // Closes the writer. Check FileSink::close() too: the sink may still buffer.
    bool finish();

    std::int64_t framesWritten() const noexcept;

private:
    template <typename Sample>
    bool appendFrames(const Sample* const* channels, int numFramesToWrite);

    std::vector<std::uint8_t> buildHeader(std::uint64_t riffSize, bool asRF64) const;

    ByteSink* sink = nullptr;
    BitDepth depth = BitDepth::pcm24;
    int numChannels = 0;
    std::uint32_t storedRate = 0;
    std::uint32_t mask = 0;
    bool padded = true;
    bool metadataFirst = true;
    bool alwaysRF64 = false;
    std::vector<std::uint8_t> metadataBytes;
    std::int64_t headerStart = 0;
    std::int64_t headerBytes = 0;
    std::int64_t dataBytes = 0;
    std::int64_t frames = 0;
    bool failed = false;
    std::vector<std::uint8_t> scratch;
};
} // namespace MakeASound::Files
