#pragma once

#include <cstdint>
#include <string>

namespace MakeASound::Files::Detail
{
// Reads 0 outside the present bytes, so a chunk cut short parses as zeros.
struct PresentBytes
{
    std::uint8_t at(std::int64_t offset) const noexcept
    {
        return offset >= 0 && offset < size ? bytes[offset] : 0;
    }

    std::uint16_t u16(std::int64_t offset) const noexcept
    {
        return (std::uint16_t) (at(offset) | (at(offset + 1) << 8));
    }

    std::uint32_t u32(std::int64_t offset) const noexcept
    {
        return (std::uint32_t) u16(offset) | ((std::uint32_t) u16(offset + 2) << 16);
    }

    std::uint64_t u64(std::int64_t offset) const noexcept
    {
        return (std::uint64_t) u32(offset) | ((std::uint64_t) u32(offset + 4) << 32);
    }

    std::uint32_t u32BE(std::int64_t offset) const noexcept
    {
        return ((std::uint32_t) at(offset) << 24)
               | ((std::uint32_t) at(offset + 1) << 16)
               | ((std::uint32_t) at(offset + 2) << 8)
               | (std::uint32_t) at(offset + 3);
    }

    std::uint16_t u16BE(std::int64_t offset) const noexcept
    {
        return (std::uint16_t) ((at(offset) << 8) | at(offset + 1));
    }

    // Stops at a zero, the width or the end, whichever comes first.
    std::string text(std::int64_t offset, std::int64_t width) const
    {
        auto out = std::string();

        for (auto index = offset; index < offset + width && index < size; ++index)
        {
            if (index < 0 || bytes[index] == 0)
                break;

            out.push_back((char) bytes[index]);
        }

        return out;
    }

    PresentBytes range(std::int64_t offset, std::int64_t length) const noexcept
    {
        if (offset < 0 || offset >= size || length <= 0)
            return {};

        auto available = size - offset;
        return {bytes + offset, length < available ? length : available};
    }

    const std::uint8_t* bytes = nullptr;
    std::int64_t size = 0;
};
} // namespace MakeASound::Files::Detail
