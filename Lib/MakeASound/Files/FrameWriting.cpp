#include "FrameWriting.h"
#include "../Common/ByteOrder.h"
#include "ConversionRules.h"

#include <ESIMD/ESIMD.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <type_traits>

namespace MakeASound::Files::Detail
{
namespace FrameEncoding
{
using namespace ByteOrder;

template <Encoding encoding>
void storeU32(std::uint8_t* out, std::uint32_t word) noexcept
{
    if constexpr (isLittleEndian(encoding))
    {
        storeU32LE(out, word);
    }
    else
    {
        out[0] = (std::uint8_t) (word >> 24);
        out[1] = (std::uint8_t) (word >> 16);
        out[2] = (std::uint8_t) (word >> 8);
        out[3] = (std::uint8_t) word;
    }
}

template <Encoding encoding>
void storeU64(std::uint8_t* out, std::uint64_t word) noexcept
{
    auto low = (std::uint32_t) word;
    auto high = (std::uint32_t) (word >> 32);

    if constexpr (isLittleEndian(encoding))
    {
        storeU32<encoding>(out, low);
        storeU32<encoding>(out + 4, high);
    }
    else
    {
        storeU32<encoding>(out, high);
        storeU32<encoding>(out + 4, low);
    }
}

template <Encoding encoding, typename Sample>
void store(std::uint8_t* out, Sample sample) noexcept
{
    constexpr auto isFloatInput = std::is_same_v<Sample, float>;

    if constexpr (isFloat32(encoding))
    {
        auto value = 0.0f;

        if constexpr (isFloatInput)
            value = sample;
        else
            value = fromFullScale(sample);

        storeU32<encoding>(out, std::bit_cast<std::uint32_t>(value));
    }
    else if constexpr (isFloat64(encoding))
    {
        auto value = 0.0;

        if constexpr (isFloatInput)
            value = (double) sample;
        else
            value = (double) sample / int32Range;

        storeU64<encoding>(out, std::bit_cast<std::uint64_t>(value));
    }
    else
    {
        auto fullScale = std::int32_t {};

        if constexpr (isFloatInput)
            fullScale = toFullScale((double) sample);
        else
            fullScale = sample;

        auto word = (std::uint32_t) fullScale;

        if constexpr (encoding == Encoding::unsigned8)
        {
            out[0] = (std::uint8_t) ((word >> 24) ^ 0x80);
        }
        else if constexpr (encoding == Encoding::signed8)
        {
            out[0] = (std::uint8_t) (word >> 24);
        }
        else if constexpr (encoding == Encoding::int16LE)
        {
            out[0] = (std::uint8_t) (word >> 16);
            out[1] = (std::uint8_t) (word >> 24);
        }
        else if constexpr (encoding == Encoding::int16BE)
        {
            out[0] = (std::uint8_t) (word >> 24);
            out[1] = (std::uint8_t) (word >> 16);
        }
        else if constexpr (encoding == Encoding::int24LE)
        {
            out[0] = (std::uint8_t) (word >> 8);
            out[1] = (std::uint8_t) (word >> 16);
            out[2] = (std::uint8_t) (word >> 24);
        }
        else if constexpr (encoding == Encoding::int24BE)
        {
            out[0] = (std::uint8_t) (word >> 24);
            out[1] = (std::uint8_t) (word >> 16);
            out[2] = (std::uint8_t) (word >> 8);
        }
        else
        {
            storeU32<encoding>(out, word);
        }
    }
}

template <Encoding encoding>
void encodeSamples(const float* in, std::uint8_t* out, int count) noexcept
{
    if constexpr (encoding == Encoding::int16LE)
        esimd::floatToInt16(in, out, count);
    else if constexpr (encoding == Encoding::int16BE)
        esimd::floatToInt16BE(in, out, count);
    else if constexpr (encoding == Encoding::int24LE)
        esimd::floatToInt24(in, out, count);
    else if constexpr (encoding == Encoding::int24BE)
        esimd::floatToInt24BE(in, out, count);
    else if constexpr (encoding == Encoding::int32LE)
        esimd::floatToInt32(in, out, count);
    else if constexpr (encoding == Encoding::int32BE)
        esimd::floatToInt32BE(in, out, count);
    else
    {
        static_assert(encoding == Encoding::float32LE);
        std::memcpy(out, in, (std::size_t) count * sizeof(float));
    }
}

inline bool isFullStereo(const float* const* channels, int numChannels) noexcept
{
    return numChannels == 2 && channels[0] != nullptr && channels[1] != nullptr;
}

inline void interleave(const float* const* channels,
                       int numChannels,
                       int firstFrame,
                       int numFrames,
                       float* out) noexcept
{
    if (isFullStereo(channels, numChannels))
        return esimd::interleave(
            channels[0] + firstFrame, channels[1] + firstFrame, out, numFrames);

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto* in = channels[channel];

        for (auto frame = 0; frame < numFrames; ++frame)
            out[frame * numChannels + channel] =
                in == nullptr ? 0.0f : in[firstFrame + frame];
    }
}

template <Encoding encoding>
void encodeInBlocks(const float* const* channels,
                    int numChannels,
                    int firstFrame,
                    int numFrames,
                    std::uint8_t* out) noexcept
{
    auto blockFrames = floatBlockSize / numChannels;
    FloatBlock block;

    for (auto done = 0; done < numFrames;)
    {
        auto count = std::min(blockFrames, numFrames - done);
        auto numSamples = count * numChannels;

        interleave(channels, numChannels, firstFrame + done, count, block.data());
        encodeSamples<encoding>(block.data(), out, numSamples);

        out += numSamples * bytesPerSample(encoding);
        done += count;
    }
}

template <Encoding encoding, typename Sample>
void encodeFrames(const Sample* const* channels,
                  int numChannels,
                  int firstFrame,
                  int numFrames,
                  std::uint8_t* out) noexcept
{
    if constexpr (std::is_same_v<Sample, float> && hasVectorConversion(encoding))
    {
        if (numChannels == 1 && channels[0] != nullptr)
            return encodeSamples<encoding>(channels[0] + firstFrame, out, numFrames);

        constexpr auto anyChannelCount = isInteger(encoding);

        if ((anyChannelCount && numChannels <= floatBlockSize)
            || isFullStereo(channels, numChannels))
            return encodeInBlocks<encoding>(
                channels, numChannels, firstFrame, numFrames, out);
    }

    constexpr auto width = bytesPerSample(encoding);
    constexpr auto silence =
        std::uint8_t {encoding == Encoding::unsigned8 ? 0x80 : 0};
    auto stride = numChannels * width;

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto* in = channels[channel];
        auto* at = out + channel * width;

        if (in == nullptr)
        {
            for (auto frame = 0; frame < numFrames; ++frame, at += stride)
                std::fill(at, at + width, silence);

            continue;
        }

        in += firstFrame;

        for (auto frame = 0; frame < numFrames; ++frame, at += stride)
            store<encoding>(at, in[frame]);
    }
}

template <typename Sample>
void encode(Encoding encoding,
            const Sample* const* channels,
            int numChannels,
            int firstFrame,
            int numFrames,
            std::uint8_t* out) noexcept
{
    dispatchEncoding(encoding,
                     [&](auto tag) noexcept
                     {
                         encodeFrames<decltype(tag)::value>(
                             channels, numChannels, firstFrame, numFrames, out);
                     });
}

template <typename Sample>
int write(ByteSink& sink,
          Span<std::uint8_t> scratch,
          Encoding encoding,
          const Sample* const* channels,
          int numChannels,
          int numFrames)
{
    auto frameBytes = numChannels * bytesPerSample(encoding);
    auto chunkFrames = (int) (scratch.getSize() / (std::size_t) frameBytes);

    for (auto done = 0; done < numFrames;)
    {
        auto count = std::min(chunkFrames, numFrames - done);
        encode(encoding, channels, numChannels, done, count, scratch.data());

        if (!sink.write(
                Span<const std::uint8_t>(scratch.data(), count * frameBytes)))
            return done;

        done += count;
    }

    return numFrames;
}
} // namespace FrameEncoding

std::vector<std::uint8_t> makeWriteScratch(int numChannels, Encoding encoding)
{
    return makeReadScratch(numChannels, encoding);
}

int writeFrames(ByteSink& sink,
                Span<std::uint8_t> scratch,
                Encoding encoding,
                const float* const* channels,
                int numChannels,
                int numFrames)
{
    return FrameEncoding::write(
        sink, scratch, encoding, channels, numChannels, numFrames);
}

int writeFrames(ByteSink& sink,
                Span<std::uint8_t> scratch,
                Encoding encoding,
                const std::int32_t* const* channels,
                int numChannels,
                int numFrames)
{
    return FrameEncoding::write(
        sink, scratch, encoding, channels, numChannels, numFrames);
}
} // namespace MakeASound::Files::Detail
