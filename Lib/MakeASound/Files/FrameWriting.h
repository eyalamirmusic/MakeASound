#pragma once

// Internal: what WavWriter and AiffWriter share: building headers in either byte
// order, and encoding per-channel float or full-scale int32 buffers into
// interleaved frames written to a ByteSink. The sample encodings are
// FrameReading.h's, so a writer and a reader name a format the same way.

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
// Appends numbers in 'order', ids and texts to a byte vector.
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

    // The text, a terminating zero, and one more zero when that makes the count
    // odd: the INFO/adtl text convention.
    ByteBuilder& textField(const std::string& text)
    {
        append(text);
        return zeros(textFieldSize(text) - text.size());
    }

    // A whole chunk: id, size, payload, and the pad byte for an odd payload.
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

// The buffer writeFrames encodes through: a whole number of frames, at least one,
// about 64 KB. Allocated once, when a writer opens.
std::vector<std::uint8_t> makeWriteScratch(int numChannels, Encoding encoding);

// Encodes numFrames frames, frame f of channel c from channels[c][f] (a null
// channel writes silence), interleaved channel 0 first, into the sink a scratch
// at a time. Float input goes to an integer encoding through floatToInt32's
// full-scale value and an arithmetic shift, and to a float one unchanged (widened
// for 64 bits); int32 input is shifted, or for float32 int32ToFloat'd (for
// float64, divided by 2^31 exactly).
// Returns how many frames the sink accepted: numFrames, or fewer when a write
// failed. Allocates nothing itself.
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
