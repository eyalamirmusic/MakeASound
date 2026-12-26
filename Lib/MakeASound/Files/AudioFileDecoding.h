#pragma once

#include "AudioFileLoading.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace MakeASound::Files::Detail
{
// Always nullopt unless canLoadFlac().
std::optional<LoadedAudio> loadFlac(ByteSource& source,
                                    double maxSeconds = unlimitedSeconds);

inline std::int64_t limitFrames(std::int64_t numFrames,
                                double sampleRate,
                                double maxSeconds) noexcept
{
    auto most = std::max(1.0, std::ceil(maxSeconds * sampleRate));
    auto isWithinLimit = most >= static_cast<double>(numFrames);
    return isWithinLimit ? numFrames : static_cast<std::int64_t>(most);
}

// Buffer counts its samples, padding included, in an int.
inline bool fitsInBuffer(int numChannels, std::int64_t numFrames) noexcept
{
    constexpr auto mostPaddingPerChannel = 64;
    constexpr auto mostSamples = std::numeric_limits<int>::max();
    return numFrames <= mostSamples / numChannels - mostPaddingPerChannel;
}

template <typename Reader>
std::optional<LoadedAudio> decodeOpened(Reader& reader, double maxSeconds)
{
    auto channels = reader.numChannels();
    auto framesInFile = reader.numFrames();
    auto rate = reader.sampleRate();

    if (channels <= 0 || framesInFile <= 0 || rate <= 0.0)
        return std::nullopt;

    auto frames = limitFrames(framesInFile, rate, maxSeconds);

    if (!fitsInBuffer(channels, frames))
        return std::nullopt;

    auto numFrames = static_cast<int>(frames);
    auto loaded = LoadedAudio {Buffer(channels, numFrames), rate, framesInFile};

    constexpr auto maxFramesPerRead = 65536;
    auto pointers = std::vector<float*>(static_cast<std::size_t>(channels));

    for (auto start = 0; start < numFrames; start += maxFramesPerRead)
    {
        auto count = std::min(maxFramesPerRead, numFrames - start);

        for (auto channel = 0; channel < channels; ++channel)
            pointers[static_cast<std::size_t>(channel)] =
                loaded.audio.getChannelPointer(channel) + start;

        if (!reader.read(start, count, pointers.data()))
            return std::nullopt;
    }

    return loaded;
}

// Also nullopt when the memory for it cannot be had.
template <typename Reader>
std::optional<LoadedAudio> decodeFile(ByteSource& source,
                                      double maxSeconds = unlimitedSeconds)
{
    try
    {
        auto reader = Reader();

        if (!reader.open(source))
            return std::nullopt;

        return decodeOpened(reader, maxSeconds);
    }
    catch (...)
    {
        return std::nullopt;
    }
}
} // namespace MakeASound::Files::Detail
