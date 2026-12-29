#pragma once

// The FLAC fixtures: Stereo16.flac, Mono24.flac, Mono8.flac and Stereo32.flac in
// Fixtures/, whose bytes Tests/CMakeLists.txt writes into <name>Flac.inc at
// configure time (only with MAKEASOUND_BUILD_FLAC).
//
// They were made with flac 1.5.0 from the samples stereo16At(), mono24At(),
// mono8At() and stereo32At() give, as interleaved little-endian raw files:
//   flac --force-raw-format --endian=little --sign=signed --channels=2 --bps=16
//     --sample-rate=44100 -8 -b 4096 --no-padding --no-seektable
//     -o Stereo16.flac stereo16.raw
//   flac --force-raw-format --endian=little --sign=signed --channels=1 --bps=24
//     --sample-rate=48000 -8 -b 1024 --no-padding --no-seektable
//     -o Mono24.flac mono24.raw
//   flac --force-raw-format --endian=little --sign=signed --channels=1 --bps=8
//     --sample-rate=22050 -8 -b 1024 --no-padding --no-seektable
//     -o Mono8.flac mono8.raw
//   flac --force-raw-format --endian=little --sign=signed --channels=2 --bps=32
//     --sample-rate=96000 -8 -b 1024 --no-padding --no-seektable
//     -o Stereo32.flac stereo32.raw

#include <cstdint>
#include <limits>

namespace FlacFixture
{
inline constexpr unsigned char stereo16[] = {
#include "Stereo16Flac.inc"
};

inline constexpr unsigned char mono24[] = {
#include "Mono24Flac.inc"
};

inline constexpr unsigned char mono8[] = {
#include "Mono8Flac.inc"
};

inline constexpr unsigned char stereo32[] = {
#include "Stereo32Flac.inc"
};

inline constexpr auto stereo16Frames = 14000;
inline constexpr auto stereo16BlockFrames = 4096;
inline constexpr auto mono24Frames = 5000;
inline constexpr auto mono8Frames = 6000;
inline constexpr auto stereo32Frames = 5000;

inline int triangleAt(int frame, int period, int peak)
{
    auto phase = frame % period;
    auto half = period / 2;
    auto rising = phase < half ? phase : period - phase;
    return (int) (std::int64_t {rising} * 2 * peak / half - peak);
}

inline int noiseAt(int frame, int numBits)
{
    auto x = (std::uint32_t) frame * 2654435761u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    return (int) (x & ((1u << numBits) - 1u)) - (1 << (numBits - 1));
}

// Full scale on both sides of the first block boundary.
inline int stereo16At(int channel, int frame)
{
    if (frame == 4095)
        return channel == 0 ? 32767 : -32768;

    if (frame == 4096)
        return channel == 0 ? -32768 : 32767;

    auto left = triangleAt(frame, 200, 12000);
    return channel == 0 ? left : -left + noiseAt(frame, 3);
}

// Two silent blocks, then a triangle with noise.
inline int mono24At(int frame)
{
    if (frame < 2048)
        return 0;

    if (frame == 3000)
        return 8388607;

    if (frame == 3001)
        return -8388608;

    return triangleAt(frame, 400, 4000000) + noiseAt(frame, 9);
}

// Two blocks of ramps from -128 to 127, then a triangle with noise.
inline int mono8At(int frame)
{
    if (frame < 2048)
        return frame % 256 - 128;

    return triangleAt(frame, 300, 120) + noiseAt(frame, 3);
}

// Channels of opposite sign, near full scale at each peak of the triangle and at
// full scale on two of them.
inline int stereo32At(int channel, int frame)
{
    constexpr auto lowest = std::numeric_limits<std::int32_t>::min();
    constexpr auto highest = std::numeric_limits<std::int32_t>::max();

    if (frame == 1024)
        return channel == 0 ? lowest : highest;

    if (frame == 1280)
        return channel == 0 ? highest : lowest;

    auto left = triangleAt(frame, 512, 2147480000) + noiseAt(frame, 8);
    return channel == 0 ? left : -left + noiseAt(frame, 3);
}
} // namespace FlacFixture
