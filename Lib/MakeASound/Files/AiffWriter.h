#pragma once

#include "BitDepth.h"
#include "ByteStreams.h"

#include <cstdint>
#include <vector>

namespace MakeASound::Files
{
struct AiffWriterOptions
{
    double sampleRate = 44100.0; // any finite rate above 0, stored exactly
    int numChannels = 2; // 1 to 32767
    BitDepth bitDepth = BitDepth::pcm24;

    // An AIFF-C file of little-endian 16-bit samples ('sowt') instead of a plain
    // AIFF file of big-endian ones. pcm16 only: open() refuses it with any other
    // depth, since Core Audio reads every 'sowt' file as 16-bit. The float depths
    // are always AIFF-C, big-endian ('fl32', 'fl64').
    bool littleEndian = false;
};

// Writes an AIFF or AIFF-C file into a ByteSink: the header at open(), samples as
// they come, and the final sizes, patched into the header, at finish(). The
// header starts at the sink's position at open(). Plain AIFF holds big-endian
// PCM (8-bit signed); AIFF-C adds an 'FVER' chunk and names its compression type
// in COMM. Samples only: no metadata chunk is written.
//
// The sink is not owned and must outlive the writer, or its finish().
class AiffWriter
{
public:
    AiffWriter() = default;

    // Finishes the file if open() succeeded and finish() was not called. Its result
    // (and any exception from the sink) is lost there: call finish() to know.
    ~AiffWriter();

    AiffWriter(const AiffWriter&) = delete;
    AiffWriter& operator=(const AiffWriter&) = delete;

    // Validates the options and writes the header of a file with no frames. False
    // (and nothing written) for invalid options or a sink that refuses the bytes.
    bool open(ByteSink& sink, const AiffWriterOptions& options);
    bool isOpen() const noexcept;

    // Appends numFramesToWrite frames, channel c from channels[c] (a null channel
    // writes silence). Float to integer through floatToInt32 then an arithmetic
    // shift to the depth; float32 files store the floats unchanged, float64 ones
    // the floats widened. A write that would take a size field past 32 bits (the
    // FORM size, the largest, at about 4 GB) is refused: false, nothing written,
    // and the writer still open, with the file as it was.
    bool write(const float* const* channels, int numFramesToWrite);

    // The same from full-scale int32 samples: shifted to the depth, or for a
    // float32 file int32ToFloat (for float64, divided by 2^31 exactly).
    bool writeInt32(const std::int32_t* const* channels, int numFramesToWrite);

    // Pads the sound data to an even length, rewrites the header with the final
    // sizes and frame count, and leaves the sink's position at the end of the
    // file. The writer is closed afterwards. False if it was not open or a sink
    // operation failed.
    //
    // True means the sink accepted every byte, not that they reached a disk: a
    // FileSink buffers, so a full disk can show only when it flushes. Check
    // FileSink::close() as well before trusting the file.
    bool finish();

    std::int64_t framesWritten() const noexcept;

private:
    template <typename Sample>
    bool appendFrames(const Sample* const* channels, int numFramesToWrite);

    // Everything before the samples, for the current sizes: FORM, FVER for
    // AIFF-C, COMM, and the SSND chunk's header with its offset and block size.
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
