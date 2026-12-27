#include "SampleConversion.h"

#include "../Common/ByteOrder.h"

#include <ESIMD/ESIMD.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace MakeASound::ASIO
{

namespace
{
using Word = std::uint32_t;

constexpr auto bytesPerWord = (int) sizeof(Word);
constexpr auto bytesPerDouble = (int) sizeof(double);
constexpr auto wordsPerBlock = 256;
using WordBlock = std::array<Word, wordsPerBlock>;

Word loadWord(const std::uint8_t* bytes, std::endian order) noexcept
{
    return order == std::endian::little ? ByteOrder::loadU32LE(bytes)
                                        : ByteOrder::loadU32BE(bytes);
}

void storeWord(std::uint8_t* bytes, Word word, std::endian order) noexcept
{
    if (order == std::endian::little)
        ByteOrder::storeU32LE(bytes, word);
    else
        ByteOrder::storeU32BE(bytes, word);
}

// The low `bits` of each word hold the sample. What is above them is ignored when
// reading, and is the sign when writing.
void alignedToFloat(const std::uint8_t* in,
                    float* out,
                    int count,
                    int bits,
                    std::endian order) noexcept
{
    auto block = WordBlock {};
    auto shift = 32 - bits;

    for (auto done = 0; done < count; done += wordsPerBlock)
    {
        auto numWords = std::min(wordsPerBlock, count - done);

        for (auto i = 0; i < numWords; ++i)
            block[i] = loadWord(in + (done + i) * bytesPerWord, order) << shift;

        esimd::int32ToFloat(reinterpret_cast<const std::uint8_t*>(block.data()),
                            out + done,
                            numWords);
    }
}

void floatToAligned(const float* in,
                    std::uint8_t* out,
                    int count,
                    int bits,
                    std::endian order) noexcept
{
    auto block = WordBlock {};
    auto shift = 32 - bits;

    for (auto done = 0; done < count; done += wordsPerBlock)
    {
        auto numWords = std::min(wordsPerBlock, count - done);

        esimd::floatToInt32(
            in + done, reinterpret_cast<std::uint8_t*>(block.data()), numWords);

        for (auto i = 0; i < numWords; ++i)
        {
            auto sample = (std::int32_t) block[i] >> shift;
            storeWord(out + (done + i) * bytesPerWord, (Word) sample, order);
        }
    }
}

void float32BEToFloat(const std::uint8_t* in, float* out, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
        out[i] = std::bit_cast<float>(ByteOrder::loadU32BE(in + i * bytesPerWord));
}

void floatToFloat32BE(const float* in, std::uint8_t* out, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
        ByteOrder::storeU32BE(out + i * bytesPerWord, std::bit_cast<Word>(in[i]));
}

void float64ToFloat(const std::uint8_t* in, float* out, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
    {
        auto sample = 0.0;
        std::memcpy(&sample, in + i * bytesPerDouble, sizeof(sample));
        out[i] = (float) sample;
    }
}

void floatToFloat64(const float* in, std::uint8_t* out, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
    {
        auto sample = (double) in[i];
        std::memcpy(out + i * bytesPerDouble, &sample, sizeof(sample));
    }
}

void float64BEToFloat(const std::uint8_t* in, float* out, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
    {
        auto bits = ByteOrder::loadU64BE(in + i * bytesPerDouble);
        out[i] = (float) std::bit_cast<double>(bits);
    }
}

void floatToFloat64BE(const float* in, std::uint8_t* out, int count) noexcept
{
    for (auto i = 0; i < count; ++i)
    {
        auto bits = std::bit_cast<std::uint64_t>((double) in[i]);
        auto* bytes = out + i * bytesPerDouble;
        ByteOrder::storeU32BE(bytes, (Word) (bits >> 32));
        ByteOrder::storeU32BE(bytes + bytesPerWord, (Word) bits);
    }
}
} // namespace

bool isSupported(ASIOSampleType type) noexcept
{
    return getBytesPerSample(type) > 0;
}

int getBytesPerSample(ASIOSampleType type) noexcept
{
    switch (type)
    {
        case ASIOSTInt16LSB:
        case ASIOSTInt16MSB:
            return 2;

        case ASIOSTInt24LSB:
        case ASIOSTInt24MSB:
            return 3;

        case ASIOSTInt32LSB:
        case ASIOSTInt32MSB:
        case ASIOSTFloat32LSB:
        case ASIOSTFloat32MSB:
        case ASIOSTInt32LSB16:
        case ASIOSTInt32LSB18:
        case ASIOSTInt32LSB20:
        case ASIOSTInt32LSB24:
        case ASIOSTInt32MSB16:
        case ASIOSTInt32MSB18:
        case ASIOSTInt32MSB20:
        case ASIOSTInt32MSB24:
            return 4;

        case ASIOSTFloat64LSB:
        case ASIOSTFloat64MSB:
            return 8;

        default:
            return 0;
    }
}

void toFloat(ASIOSampleType type,
             const void* source,
             float* dest,
             int numSamples) noexcept
{
    if (numSamples <= 0)
        return;

    constexpr auto little = std::endian::little;
    constexpr auto big = std::endian::big;
    auto* in = static_cast<const std::uint8_t*>(source);

    switch (type)
    {
        case ASIOSTInt16LSB:
            return esimd::int16ToFloat(in, dest, numSamples);
        case ASIOSTInt16MSB:
            return esimd::int16BEToFloat(in, dest, numSamples);
        case ASIOSTInt24LSB:
            return esimd::int24ToFloat(in, dest, numSamples);
        case ASIOSTInt24MSB:
            return esimd::int24BEToFloat(in, dest, numSamples);
        case ASIOSTInt32LSB:
            return esimd::int32ToFloat(in, dest, numSamples);
        case ASIOSTInt32MSB:
            return esimd::int32BEToFloat(in, dest, numSamples);

        case ASIOSTInt32LSB16:
            return alignedToFloat(in, dest, numSamples, 16, little);
        case ASIOSTInt32LSB18:
            return alignedToFloat(in, dest, numSamples, 18, little);
        case ASIOSTInt32LSB20:
            return alignedToFloat(in, dest, numSamples, 20, little);
        case ASIOSTInt32LSB24:
            return alignedToFloat(in, dest, numSamples, 24, little);
        case ASIOSTInt32MSB16:
            return alignedToFloat(in, dest, numSamples, 16, big);
        case ASIOSTInt32MSB18:
            return alignedToFloat(in, dest, numSamples, 18, big);
        case ASIOSTInt32MSB20:
            return alignedToFloat(in, dest, numSamples, 20, big);
        case ASIOSTInt32MSB24:
            return alignedToFloat(in, dest, numSamples, 24, big);

        case ASIOSTFloat32LSB:
            std::memcpy(dest, in, (std::size_t) numSamples * sizeof(float));
            return;
        case ASIOSTFloat32MSB:
            return float32BEToFloat(in, dest, numSamples);
        case ASIOSTFloat64LSB:
            return float64ToFloat(in, dest, numSamples);
        case ASIOSTFloat64MSB:
            return float64BEToFloat(in, dest, numSamples);

        default:
            std::fill_n(dest, numSamples, 0.0f);
    }
}

void fromFloat(ASIOSampleType type,
               const float* source,
               void* dest,
               int numSamples) noexcept
{
    if (numSamples <= 0)
        return;

    constexpr auto little = std::endian::little;
    constexpr auto big = std::endian::big;
    auto* out = static_cast<std::uint8_t*>(dest);

    switch (type)
    {
        case ASIOSTInt16LSB:
            return esimd::floatToInt16(source, out, numSamples);
        case ASIOSTInt16MSB:
            return esimd::floatToInt16BE(source, out, numSamples);
        case ASIOSTInt24LSB:
            return esimd::floatToInt24(source, out, numSamples);
        case ASIOSTInt24MSB:
            return esimd::floatToInt24BE(source, out, numSamples);
        case ASIOSTInt32LSB:
            return esimd::floatToInt32(source, out, numSamples);
        case ASIOSTInt32MSB:
            return esimd::floatToInt32BE(source, out, numSamples);

        case ASIOSTInt32LSB16:
            return floatToAligned(source, out, numSamples, 16, little);
        case ASIOSTInt32LSB18:
            return floatToAligned(source, out, numSamples, 18, little);
        case ASIOSTInt32LSB20:
            return floatToAligned(source, out, numSamples, 20, little);
        case ASIOSTInt32LSB24:
            return floatToAligned(source, out, numSamples, 24, little);
        case ASIOSTInt32MSB16:
            return floatToAligned(source, out, numSamples, 16, big);
        case ASIOSTInt32MSB18:
            return floatToAligned(source, out, numSamples, 18, big);
        case ASIOSTInt32MSB20:
            return floatToAligned(source, out, numSamples, 20, big);
        case ASIOSTInt32MSB24:
            return floatToAligned(source, out, numSamples, 24, big);

        case ASIOSTFloat32LSB:
            std::memcpy(out, source, (std::size_t) numSamples * sizeof(float));
            return;
        case ASIOSTFloat32MSB:
            return floatToFloat32BE(source, out, numSamples);
        case ASIOSTFloat64LSB:
            return floatToFloat64(source, out, numSamples);
        case ASIOSTFloat64MSB:
            return floatToFloat64BE(source, out, numSamples);

        default:
            return;
    }
}

} // namespace MakeASound::ASIO
