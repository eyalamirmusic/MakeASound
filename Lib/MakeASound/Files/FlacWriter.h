#pragma once

#include "BitDepth.h"
#include "ByteStreams.h"

#include <cstdint>
#include <memory>

namespace MakeASound::Files
{
struct FlacWriterOptions
{
    double sampleRate = 44100.0; // stored as its integer part, 1 to 1048575
    int numChannels = 2; // 1 to 8
    BitDepth bitDepth = BitDepth::pcm24; // pcm16 or pcm24
    int compressionLevel = 5; // 0 (fastest) to 8 (smallest)
};

// The sink must outlive the writer, or its finish().
class FlacWriter
{
public:
    FlacWriter();

    // Finishes an open file; call finish() to see the result.
    ~FlacWriter();

    FlacWriter(const FlacWriter&) = delete;
    FlacWriter& operator=(const FlacWriter&) = delete;

    bool open(ByteSink& sink, const FlacWriterOptions& options);
    bool isOpen() const noexcept;

    // A null channel writes silence.
    bool write(const float* const* channels, int numFramesToWrite);
    bool writeInt32(const std::int32_t* const* channels, int numFramesToWrite);

    // Closes the writer. Check FileSink::close() too: the sink may still buffer.
    bool finish();

    // Once the writer has failed, only the frames that reached the sink.
    std::int64_t framesWritten() const noexcept;

private:
    template <typename Sample>
    bool appendFrames(const Sample* const* channels, int numFramesToWrite);

    struct Encoder;

    std::unique_ptr<Encoder> encoder;
    std::int64_t frames = 0;
};
} // namespace MakeASound::Files
