#include "FrameWriting.h"
#include "../Common/ByteOrder.h"
#include "ConversionRules.h"

#include <algorithm>
#include <bit>
#include <type_traits>

namespace MakeASound::Files::Detail
{
namespace FrameEncoding
{
using namespace ByteOrder;

constexpr int sampleBytes(Encoding encoding) noexcept
{
    switch (encoding)
    {
        case Encoding::unsigned8:
        case Encoding::signed8:
            return 1;
        case Encoding::int16LE:
        case Encoding::int16BE:
            return 2;
        case Encoding::int24LE:
        case Encoding::int24BE:
            return 3;
        case Encoding::int32LE:
        case Encoding::int32BE:
        case Encoding::float32LE:
        case Encoding::float32BE:
            return 4;
        case Encoding::float64LE:
        case Encoding::float64BE:
            return 8;
    }

    return 1;
}

constexpr bool isFloat32(Encoding encoding) noexcept
{
    return encoding == Encoding::float32LE || encoding == Encoding::float32BE;
}

constexpr bool isFloat64(Encoding encoding) noexcept
{
    return encoding == Encoding::float64LE || encoding == Encoding::float64BE;
}

constexpr bool isLittleEndian(Encoding encoding) noexcept
{
    return encoding == Encoding::int16LE || encoding == Encoding::int24LE
           || encoding == Encoding::int32LE || encoding == Encoding::float32LE
           || encoding == Encoding::float64LE;
}

// Inline, unlike ByteOrder's storeU32BE: it runs per sample.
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

// One sample in the encoding: float input through the full-scale int32, int32
// input as it is; float files take float input's value unchanged.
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
            value = (double) sample / 2147483648.0;

        storeU64<encoding>(out, std::bit_cast<std::uint64_t>(value));
    }
    else
    {
        auto fullScale = std::int32_t {};

        if constexpr (isFloatInput)
            fullScale = toFullScale((double) sample);
        else
            fullScale = sample;

        // The top bytes of the full-scale value are the arithmetic shift's low ones.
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

template <Encoding encoding, typename Sample>
void encodeFrames(const Sample* const* channels,
                  int numChannels,
                  int firstFrame,
                  int numFrames,
                  std::uint8_t* out) noexcept
{
    constexpr auto width = sampleBytes(encoding);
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
    switch (encoding)
    {
        case Encoding::unsigned8:
            return encodeFrames<Encoding::unsigned8>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::signed8:
            return encodeFrames<Encoding::signed8>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::int16LE:
            return encodeFrames<Encoding::int16LE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::int16BE:
            return encodeFrames<Encoding::int16BE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::int24LE:
            return encodeFrames<Encoding::int24LE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::int24BE:
            return encodeFrames<Encoding::int24BE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::int32LE:
            return encodeFrames<Encoding::int32LE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::int32BE:
            return encodeFrames<Encoding::int32BE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::float32LE:
            return encodeFrames<Encoding::float32LE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::float32BE:
            return encodeFrames<Encoding::float32BE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::float64LE:
            return encodeFrames<Encoding::float64LE>(
                channels, numChannels, firstFrame, numFrames, out);
        case Encoding::float64BE:
            return encodeFrames<Encoding::float64BE>(
                channels, numChannels, firstFrame, numFrames, out);
    }
}

template <typename Sample>
int write(ByteSink& sink,
          Span<std::uint8_t> scratch,
          Encoding encoding,
          const Sample* const* channels,
          int numChannels,
          int numFrames)
{
    auto frameBytes = numChannels * sampleBytes(encoding);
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
