#pragma once

namespace MakeASound::Files
{
// The sample format a writer stores: integer PCM or IEEE float.
enum class BitDepth
{
    pcm8, // unsigned in WAV, signed in AIFF
    pcm16,
    pcm24,
    pcm32,
    float32,
    float64
};
} // namespace MakeASound::Files
