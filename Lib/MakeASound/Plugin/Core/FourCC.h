#pragma once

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

    static FourCC fromUint32(uint32_t code) noexcept;

    // Exactly four printable ASCII characters, spaces included.
    static std::optional<FourCC> fromString(std::string_view text) noexcept;

    constexpr uint32_t toUint32() const noexcept
    {
        return (uint32_t(static_cast<unsigned char>(chars[0])) << 24)
               | (uint32_t(static_cast<unsigned char>(chars[1])) << 16)
               | (uint32_t(static_cast<unsigned char>(chars[2])) << 8)
               | uint32_t(static_cast<unsigned char>(chars[3]));
    }

    // The four characters as they are, unprintable ones included.
    std::string toString() const;

    bool isPrintable() const noexcept;

    constexpr bool operator==(const FourCC&) const = default;

    char chars[4] {};
};

} // namespace MakeASound
