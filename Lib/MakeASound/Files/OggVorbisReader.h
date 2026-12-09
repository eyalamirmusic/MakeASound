#pragma once

#include "ByteStreams.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace MakeASound::Files
{
// Reads an Ogg Vorbis file (one logical stream, any channel count) from a
// ByteSource, decoded to float through stb_vorbis. Built only with
// MAKEASOUND_BUILD_OGG_VORBIS, so it is left out of MakeASoundFiles.h: include it
// directly, in a build that has it.
//
// open() copies the whole file into memory, which the decoder reads from, so
// unlike WavReader the source need not outlive the reader. Reading forward from
// where the last read() stopped decodes straight on; reading anywhere else seeks
// first. Not thread-safe: one thread reads at a time.
class OggVorbisReader
{
public:
    OggVorbisReader();
    ~OggVorbisReader();

    OggVorbisReader(const OggVorbisReader&) = delete;
    OggVorbisReader& operator=(const OggVorbisReader&) = delete;

    // Copies the file and parses its headers. True when it is an Ogg Vorbis stream
    // the decoder reads; false (and closed, every accessor at its default)
    // otherwise, or for a file past INT_MAX bytes. Opening again forgets the
    // previous file.
    bool open(ByteSource& source);
    bool isOpen() const noexcept;

    int numChannels() const noexcept; // 0 when closed
    double sampleRate() const noexcept; // 0 when closed
    std::int64_t numFrames() const noexcept; // 0 when closed

    // Reads numFramesToRead frames from frame 'startFrame' into dest[0] to
    // dest[numChannels() - 1], each as float. Frames before 0 or past the end, and
    // any a damaged stream does not decode, read as 0; a null channel pointer is
    // skipped. False (dest untouched) when closed, numFramesToRead < 0 or dest is
    // null. Never allocates.
    bool read(std::int64_t startFrame,
              int numFramesToRead,
              float* const* dest) noexcept;

private:
    // Back to the closed state, every accessor at its default.
    void forget() noexcept;

    // stb_vorbis's decoder, kept out of this header.
    struct Decoder;

    std::unique_ptr<Decoder> decoder;
    std::vector<std::uint8_t> bytes;
    std::vector<float> scratch;
    std::vector<float*> pointers;
    int channels = 0;
    double rate = 0.0;
    std::int64_t frames = 0;

    // The frame the decoder delivers next; -1 when it must seek first.
    std::int64_t position = 0;
};
} // namespace MakeASound::Files
