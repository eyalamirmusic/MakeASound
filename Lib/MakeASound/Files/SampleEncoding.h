#pragma once

#include "BitDepth.h"

#include <type_traits>

namespace MakeASound::Files::Detail
{
enum class Encoding
{
    unsigned8,
    signed8,
    int16LE,
    int16BE,
    int24LE,
    int24BE,
    int32LE,
    int32BE,
    float32LE,
    float32BE,
    float64LE,
    float64BE
};

constexpr int bytesPerSample(Encoding encoding) noexcept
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

constexpr bool isInteger(Encoding encoding) noexcept
{
    return !isFloat32(encoding) && !isFloat64(encoding);
}

constexpr bool isLittleEndian(Encoding encoding) noexcept
{
    return encoding == Encoding::int16LE || encoding == Encoding::int24LE
           || encoding == Encoding::int32LE || encoding == Encoding::float32LE
           || encoding == Encoding::float64LE;
}

template <Encoding encoding>
using EncodingTag = std::integral_constant<Encoding, encoding>;

template <typename Function>
decltype(auto) dispatchEncoding(Encoding encoding, Function&& function) noexcept
{
    switch (encoding)
    {
        case Encoding::unsigned8:
            return function(EncodingTag<Encoding::unsigned8> {});
        case Encoding::signed8:
            return function(EncodingTag<Encoding::signed8> {});
        case Encoding::int16LE:
            return function(EncodingTag<Encoding::int16LE> {});
        case Encoding::int16BE:
            return function(EncodingTag<Encoding::int16BE> {});
        case Encoding::int24LE:
            return function(EncodingTag<Encoding::int24LE> {});
        case Encoding::int24BE:
            return function(EncodingTag<Encoding::int24BE> {});
        case Encoding::int32LE:
            return function(EncodingTag<Encoding::int32LE> {});
        case Encoding::int32BE:
            return function(EncodingTag<Encoding::int32BE> {});
        case Encoding::float32LE:
            return function(EncodingTag<Encoding::float32LE> {});
        case Encoding::float32BE:
            return function(EncodingTag<Encoding::float32BE> {});
        case Encoding::float64LE:
            return function(EncodingTag<Encoding::float64LE> {});
        case Encoding::float64BE:
            return function(EncodingTag<Encoding::float64BE> {});
    }

    return function(EncodingTag<Encoding::int16LE> {});
}

constexpr int bytesPerSample(BitDepth depth) noexcept
{
    switch (depth)
    {
        case BitDepth::pcm8:
            return 1;
        case BitDepth::pcm16:
            return 2;
        case BitDepth::pcm24:
            return 3;
        case BitDepth::pcm32:
        case BitDepth::float32:
            return 4;
        case BitDepth::float64:
            return 8;
    }

    return 0;
}

constexpr bool isFloat(BitDepth depth) noexcept
{
    return depth == BitDepth::float32 || depth == BitDepth::float64;
}
} // namespace MakeASound::Files::Detail
