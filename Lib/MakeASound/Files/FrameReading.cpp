#include "FrameReading.h"
#include "../Common/ByteOrder.h"
#include "ConversionRules.h"

#include <ESIMD/ESIMD.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <type_traits>

namespace MakeASound::Files::Detail
{
namespace FrameDecoding
{
using namespace ByteOrder;

template <Encoding encoding>
std::int32_t fullScaleAt(const std::uint8_t* in) noexcept
{
    auto word = std::uint32_t {};

    if constexpr (encoding == Encoding::unsigned8)
        word = (std::uint32_t) (in[0] ^ 0x80u) << 24;
    else if constexpr (encoding == Encoding::signed8)
        word = (std::uint32_t) in[0] << 24;
    else if constexpr (encoding == Encoding::int16LE)
        word = ((std::uint32_t) in[0] << 16) | ((std::uint32_t) in[1] << 24);
    else if constexpr (encoding == Encoding::int16BE)
        word = ((std::uint32_t) in[1] << 16) | ((std::uint32_t) in[0] << 24);
    else if constexpr (encoding == Encoding::int24LE)
        word = ((std::uint32_t) in[0] << 8) | ((std::uint32_t) in[1] << 16)
               | ((std::uint32_t) in[2] << 24);
    else if constexpr (encoding == Encoding::int24BE)
        word = ((std::uint32_t) in[2] << 8) | ((std::uint32_t) in[1] << 16)
               | ((std::uint32_t) in[0] << 24);
    else if constexpr (encoding == Encoding::int32LE)
        word = loadU32LE(in);
    else
        word = loadU32BE(in);

    return (std::int32_t) word;
}

template <Encoding encoding, typename Sample>
Sample decodeAt(const std::uint8_t* in) noexcept
{
    constexpr auto toFloat = std::is_same_v<Sample, float>;

    if constexpr (isInteger(encoding))
    {
        auto value = fullScaleAt<encoding>(in);

        if constexpr (toFloat)
            return fromFullScale(value);
        else
            return value;
    }
    else if constexpr (encoding == Encoding::float32LE
                       || encoding == Encoding::float32BE)
    {
        auto bits = encoding == Encoding::float32LE ? loadU32LE(in) : loadU32BE(in);
        auto value = std::bit_cast<float>(bits);

        if constexpr (toFloat)
            return value;
        else
            return toFullScale((double) value);
    }
    else
    {
        auto bits = encoding == Encoding::float64LE ? loadU64LE(in) : loadU64BE(in);
        auto value = std::bit_cast<double>(bits);

        if constexpr (toFloat)
            return (float) value;
        else
            return toFullScale(value);
    }
}

template <Encoding encoding>
void decodeSamples(const std::uint8_t* in, float* out, int count) noexcept
{
    if constexpr (encoding == Encoding::int16LE)
        esimd::int16ToFloat(in, out, count);
    else if constexpr (encoding == Encoding::int16BE)
        esimd::int16BEToFloat(in, out, count);
    else if constexpr (encoding == Encoding::int24LE)
        esimd::int24ToFloat(in, out, count);
    else if constexpr (encoding == Encoding::int24BE)
        esimd::int24BEToFloat(in, out, count);
    else if constexpr (encoding == Encoding::int32LE)
        esimd::int32ToFloat(in, out, count);
    else if constexpr (encoding == Encoding::int32BE)
        esimd::int32BEToFloat(in, out, count);
    else
    {
        static_assert(encoding == Encoding::float32LE);
        std::memcpy(out, in, (std::size_t) count * sizeof(float));
    }
}

template <Encoding encoding>
void decodeStereo(const std::uint8_t* bytes,
                  int numFrames,
                  float* left,
                  float* right) noexcept
{
    constexpr auto blockFrames = floatBlockSize / 2;
    FloatBlock block;

    for (auto done = 0; done < numFrames;)
    {
        auto count = std::min(blockFrames, numFrames - done);

        decodeSamples<encoding>(bytes, block.data(), count * 2);
        esimd::deinterleave(block.data(), left + done, right + done, count);

        bytes += count * 2 * bytesPerSample(encoding);
        done += count;
    }
}

template <Encoding encoding, typename Sample>
void decodeFrames(const std::uint8_t* bytes,
                  int numFrames,
                  int numChannels,
                  Sample* const* dest,
                  int destOffset) noexcept
{
    if constexpr (std::is_same_v<Sample, float> && hasVectorConversion(encoding))
    {
        if (numChannels == 1 && dest[0] != nullptr)
            return decodeSamples<encoding>(bytes, dest[0] + destOffset, numFrames);

        if (numChannels == 2 && dest[0] != nullptr && dest[1] != nullptr)
            return decodeStereo<encoding>(
                bytes, numFrames, dest[0] + destOffset, dest[1] + destOffset);
    }

    constexpr auto width = bytesPerSample(encoding);
    auto stride = numChannels * width;

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto* out = dest[channel];

        if (out == nullptr)
            continue;

        out += destOffset;
        auto* in = bytes + channel * width;

        for (auto frame = 0; frame < numFrames; ++frame, in += stride)
            out[frame] = decodeAt<encoding, Sample>(in);
    }
}

template <typename Sample>
void decode(Encoding encoding,
            const std::uint8_t* bytes,
            int numFrames,
            int numChannels,
            Sample* const* dest,
            int destOffset) noexcept
{
    dispatchEncoding(encoding,
                     [&](auto tag) noexcept
                     {
                         decodeFrames<decltype(tag)::value>(
                             bytes, numFrames, numChannels, dest, destOffset);
                     });
}

template <typename Sample>
void clear(int numChannels, Sample* const* dest, int from, int to) noexcept
{
    if (from >= to)
        return;

    for (auto channel = 0; channel < numChannels; ++channel)
        if (auto* out = dest[channel])
            std::fill(out + from, out + to, Sample {});
}

template <typename Sample>
void read(const FrameLayout& layout,
          Span<std::uint8_t> scratch,
          std::int64_t startFrame,
          int numFrames,
          Sample* const* dest) noexcept
{
    auto channels = layout.numChannels;

    auto before = 0;

    if (startFrame < 0)
        before =
            startFrame <= -(std::int64_t) numFrames ? numFrames : (int) -startFrame;

    auto first = startFrame + before;
    auto inside = 0;

    if (before < numFrames && first < layout.numFrames)
        inside = (int) std::min<std::int64_t>(numFrames - before,
                                              layout.numFrames - first);

    clear(channels, dest, 0, before);
    clear(channels, dest, before + inside, numFrames);

    auto frameBytes = channels * bytesPerSample(layout.encoding);
    auto chunkFrames = (int) (scratch.getSize() / (std::size_t) frameBytes);

    for (auto done = 0; done < inside;)
    {
        auto count = std::min(chunkFrames, inside - done);
        auto offset = layout.dataOffset + (first + done) * frameBytes;
        auto got = layout.source->read(
            offset, Span<std::uint8_t>(scratch.data(), count * frameBytes));
        auto framesGot = got / frameBytes;

        decode(layout.encoding,
               scratch.data(),
               framesGot,
               channels,
               dest,
               before + done);

        auto sourceShrankSinceOpen = framesGot < count;

        if (sourceShrankSinceOpen)
        {
            clear(channels, dest, before + done + framesGot, before + inside);
            return;
        }

        done += count;
    }
}
} // namespace FrameDecoding

std::vector<std::uint8_t>
    readChunkBytes(ByteSource& source, std::int64_t offset, std::int64_t count)
{
    constexpr auto blockBytes = std::int64_t {1} << 16;
    auto bytes = std::vector<std::uint8_t>();

    while ((std::int64_t) bytes.size() < count)
    {
        auto done = (std::int64_t) bytes.size();
        auto block = std::min(blockBytes, count - done);
        bytes.resize((std::size_t) (done + block));

        auto got = source.read(offset + done,
                               Span<std::uint8_t>(bytes.data() + done, block));
        bytes.resize((std::size_t) (done + std::max(got, 0)));

        if (got < block)
            break;
    }

    return bytes;
}

std::int64_t walkLimit(std::uint64_t formSize, std::int64_t sourceSize) noexcept
{
    if (formSize == 0 || formSize >= (std::uint64_t) sourceSize - 8)
        return sourceSize;

    return 8 + (std::int64_t) formSize;
}

std::vector<std::uint8_t> makeReadScratch(int numChannels, Encoding encoding)
{
    constexpr auto targetBytes = 1 << 16;
    auto frameBytes = numChannels * bytesPerSample(encoding);
    auto frames = std::max(1, targetBytes / frameBytes);
    return std::vector<std::uint8_t>((std::size_t) (frames * frameBytes));
}

void readFrames(const FrameLayout& layout,
                Span<std::uint8_t> scratch,
                std::int64_t startFrame,
                int numFramesToRead,
                float* const* dest) noexcept
{
    FrameDecoding::read(layout, scratch, startFrame, numFramesToRead, dest);
}

void readFrames(const FrameLayout& layout,
                Span<std::uint8_t> scratch,
                std::int64_t startFrame,
                int numFramesToRead,
                std::int32_t* const* dest) noexcept
{
    FrameDecoding::read(layout, scratch, startFrame, numFramesToRead, dest);
}
} // namespace MakeASound::Files::Detail
