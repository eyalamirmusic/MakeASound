#pragma once

#include <cstdint>

namespace MakeASound::Files::Detail
{
constexpr std::uint16_t wavTagPcm = 1;
constexpr std::uint16_t wavTagFloat = 3;
constexpr std::uint16_t wavTagExtensible = 0xfffe;

constexpr std::uint32_t sizeUnknown = 0xffffffffu;

inline constexpr std::uint8_t standardSubFormatTail[12] = {
    0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71};

inline constexpr std::uint8_t ambisonicSubFormatTail[12] = {
    0x21, 0x07, 0xd3, 0x11, 0x86, 0x44, 0xc8, 0xc1, 0xca, 0x00, 0x00, 0x00};
} // namespace MakeASound::Files::Detail
