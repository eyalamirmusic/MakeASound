#pragma once

#include <cstdint>
#include <vector>

namespace MakeASound::Files::Detail
{
constexpr auto numFlacPrimingFrames = 2;

// Two silent FLAC frames that take a decoder through its largest block and its
// most residual partitions, on every channel.
std::vector<std::uint8_t>
    makeFlacPrimingFrames(int numChannels, int bitDepth, int maxBlockFrames);
} // namespace MakeASound::Files::Detail
