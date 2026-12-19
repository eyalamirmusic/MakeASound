#pragma once

#include "BitDepth.h"
#include "ByteStreams.h"

#include <cstdint>
#include <vector>

namespace MakeASound::Files
{
struct AiffWriterOptions
{
    double sampleRate = 44100.0;
    int numChannels = 2; // 1 to 32767
    BitDepth bitDepth = BitDepth::pcm24;

    // 'sowt' AIFF-C; pcm16 only.
    bool littleEndian = false;
};

// The sink must outlive the writer, or its finish().
class AiffWriter
{
public:
    AiffWriter() = default;

    // Finishes an open file; call finish() to see the result.
    ~AiffWriter();

    AiffWriter(const AiffWriter&) = delete;
    AiffWriter& operator=(const AiffWriter&) = delete;

    bool open(ByteSink& sink, const AiffWriterOptions& options);
    bool isOpen() const noexcept;

    // A null channel writes silence. False, with nothing written, past 4 GB.
    bool write(const float* const* channels, int numFramesToWrite);
    bool writeInt32(const std::int32_t* const* channels, int numFramesToWrite);

    // Closes the writer. Check FileSink::close() too: the sink may still buffer.
    bool finish();

    std::int64_t framesWritten() const noexcept;

private:
    template <typename Sample>
    bool appendFrames(const Sample* const* channels, int numFramesToWrite);

    std::vector<std::uint8_t> buildHeader() const;

    ByteSink* sink = nullptr;
    BitDepth depth = BitDepth::pcm24;
    int numChannels = 0;
    double rate = 0.0;
    bool littleEndian = false;
    std::int64_t headerStart = 0;
    std::int64_t headerBytes = 0;
    std::int64_t dataBytes = 0;
    std::int64_t frames = 0;
    bool failed = false;
    std::vector<std::uint8_t> scratch;
};
} // namespace MakeASound::Files
