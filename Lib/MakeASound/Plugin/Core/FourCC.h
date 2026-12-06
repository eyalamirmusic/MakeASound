#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace MakeASound
{

// Four characters, the identity AU uses natively. VST3's 128-bit UID is derived
// from the module's manufacturerCode plus the plugin's pluginCode, so a stable
// four-character code is all anyone writes: `.pluginCode = "Gain"`. As a word
// it is big-endian, the first character in the high byte, as an OSType holds it
// (unlike Files::FourCC, a RIFF chunk id read little-endian).
struct FourCC
{
    constexpr FourCC() = default;

    constexpr FourCC(const char (&s)[5])
        : chars {s[0], s[1], s[2], s[3]}
    {
    }

    static constexpr FourCC fromUint32(uint32_t code) noexcept
    {
        auto result = FourCC {};

        for (auto i = 0; i < 4; ++i)
            result.chars[i] = static_cast<char>((code >> (24 - 8 * i)) & 0xff);

        return result;
    }

    // Exactly four printable ASCII characters, spaces included.
    static constexpr std::optional<FourCC> fromString(std::string_view text) noexcept
    {
        if (text.size() != 4)
            return std::nullopt;

        auto result = FourCC {};

        for (auto i = 0; i < 4; ++i)
            result.chars[i] = text[static_cast<size_t>(i)];

        if (!result.isPrintable())
            return std::nullopt;

        return result;
    }

    constexpr uint32_t toUint32() const noexcept
    {
        return (uint32_t(static_cast<unsigned char>(chars[0])) << 24)
               | (uint32_t(static_cast<unsigned char>(chars[1])) << 16)
               | (uint32_t(static_cast<unsigned char>(chars[2])) << 8)
               | uint32_t(static_cast<unsigned char>(chars[3]));
    }

    // The four characters as they are, unprintable ones included.
    std::string toString() const { return std::string(chars, 4); }

    constexpr bool isPrintable() const noexcept
    {
        for (auto c: chars)
        {
            const auto value = static_cast<unsigned char>(c);

            if (value < 0x20 || value >= 0x7f)
                return false;
        }

        return true;
    }

    constexpr bool operator==(const FourCC&) const = default;

    char chars[4] {};
};

} // namespace MakeASound
