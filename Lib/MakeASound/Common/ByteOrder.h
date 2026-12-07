#pragma once

// Little- and big-endian loads and stores of unsigned words on raw bytes.

#include <cstdint>

namespace MakeASound::ByteOrder
{
std::uint16_t loadU16LE(const std::uint8_t* bytes) noexcept;
std::uint32_t loadU32LE(const std::uint8_t* bytes) noexcept;
std::uint64_t loadU64LE(const std::uint8_t* bytes) noexcept;

std::uint16_t loadU16BE(const std::uint8_t* bytes) noexcept;
std::uint32_t loadU32BE(const std::uint8_t* bytes) noexcept;
std::uint64_t loadU64BE(const std::uint8_t* bytes) noexcept;

void storeU16LE(std::uint8_t* bytes, std::uint32_t number) noexcept;
void storeU32LE(std::uint8_t* bytes, std::uint32_t number) noexcept;

void storeU16BE(std::uint8_t* bytes, std::uint32_t number) noexcept;
void storeU32BE(std::uint8_t* bytes, std::uint32_t number) noexcept;
} // namespace MakeASound::ByteOrder
