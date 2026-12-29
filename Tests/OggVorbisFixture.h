#pragma once

// The Ogg Vorbis fixture the Files/OggVorbis and MSampler/Loading Ogg cases share:
// Fixtures/Tone.ogg, whose bytes Tests/CMakeLists.txt writes into ToneOgg.inc at
// configure time (only with MAKEASOUND_BUILD_OGG_VORBIS).
//
// It was made with vorbis-tools 1.4.3 (libvorbis 1.3.7) from a 16-bit WAV:
//   oggenc -q 0 --discard-comments -s 1 tone.wav
// 2000 frames of stereo at 11025 Hz: the left channel a sine of amplitude 0.5 at
// 220.5 Hz (a period of exactly 50 frames, starting at phase 0), the right
// channel silent.

#include <cmath>
#include <cstdint>
#include <numbers>

namespace OggVorbisFixture
{
inline constexpr unsigned char toneOgg[] = {
#include "ToneOgg.inc"
};

inline constexpr auto numChannels = 2;
inline constexpr auto sampleRate = 11025.0;
inline constexpr auto numFrames = 2000;
inline constexpr auto amplitude = 0.5;
inline constexpr auto periodFrames = 50;

// What the left channel held before encoding, at 'frame'.
inline float leftAt(int frame)
{
    return (float) (amplitude
                    * std::sin(2.0 * std::numbers::pi * frame / periodFrames));
}
} // namespace OggVorbisFixture
