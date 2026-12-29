#pragma once

#include "ByteStreams.h"
#include "FourCC.h"
#include "FrameReading.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace MakeASound::Files::Detail
{
template <std::endian order>
struct ByteBuilder
{
    ByteBuilder& u8(std::uint32_t number)
    {
        bytes.push_back((std::uint8_t) number);
        return *this;
    }

    ByteBuilder& u16(std::uint32_t number)
    {
        if constexpr (order == std::endian::little)
            return u8(number).u8(number >> 8);
        else
            return u8(number >> 8).u8(number);
    }

    ByteBuilder& u32(std::uint32_t number)
    {
        if constexpr (order == std::endian::little)
            return u16(number).u16(number >> 16);
        else
            return u16(number >> 16).u16(number);
    }

    ByteBuilder& u64(std::uint64_t number)
    {
        auto low = (std::uint32_t) number;
        auto high = (std::uint32_t) (number >> 32);

        if constexpr (order == std::endian::little)
            return u32(low).u32(high);
        else
            return u32(high).u32(low);
    }

    ByteBuilder& id(FourCC code)
    {
        bytes.insert(bytes.end(), code.bytes.begin(), code.bytes.end());
        return *this;
    }

    template <typename Range>
    ByteBuilder& append(const Range& range)
    {
        bytes.insert(bytes.end(), std::begin(range), std::end(range));
        return *this;
    }

    ByteBuilder& zeros(std::size_t count)
    {
        bytes.insert(bytes.end(), count, 0);
        return *this;
    }

    // Zero-terminated, padded to an even size.
    ByteBuilder& textField(const std::string& text)
    {
        append(text);
        return zeros(textFieldSize(text) - text.size());
    }

    // Pads an odd payload.
    ByteBuilder& chunk(FourCC code, const std::vector<std::uint8_t>& payload)
    {
        id(code).u32((std::uint32_t) payload.size()).append(payload);
        return zeros(payload.size() & 1);
    }

    static std::size_t textFieldSize(const std::string& text)
    {
        return (text.size() + 2) & ~std::size_t {1};
    }

    std::vector<std::uint8_t> bytes;
};

// Allocate at open(), so writeFrames never does.
std::vector<std::uint8_t> makeWriteScratch(int numChannels, Encoding encoding);

// Returns the frames the sink accepted. A null channel writes silence.
int writeFrames(ByteSink& sink,
                Span<std::uint8_t> scratch,
                Encoding encoding,
                const float* const* channels,
                int numChannels,
                int numFrames);

int writeFrames(ByteSink& sink,
                Span<std::uint8_t> scratch,
                Encoding encoding,
                const std::int32_t* const* channels,
                int numChannels,
                int numFrames);
} // namespace MakeASound::Files::Detail
