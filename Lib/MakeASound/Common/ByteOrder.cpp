#include "ByteOrder.h"

namespace MakeASound::ByteOrder
{
std::uint16_t loadU16LE(const std::uint8_t* bytes) noexcept
{
    return (std::uint16_t) (bytes[0] | (bytes[1] << 8));
}

std::uint32_t loadU32LE(const std::uint8_t* bytes) noexcept
{
    return (std::uint32_t) bytes[0] | ((std::uint32_t) bytes[1] << 8)
           | ((std::uint32_t) bytes[2] << 16) | ((std::uint32_t) bytes[3] << 24);
}

std::uint64_t loadU64LE(const std::uint8_t* bytes) noexcept
{
    return (std::uint64_t) loadU32LE(bytes)
           | ((std::uint64_t) loadU32LE(bytes + 4) << 32);
}

std::uint16_t loadU16BE(const std::uint8_t* bytes) noexcept
{
    return (std::uint16_t) ((bytes[0] << 8) | bytes[1]);
}

std::uint32_t loadU32BE(const std::uint8_t* bytes) noexcept
{
    return ((std::uint32_t) bytes[0] << 24) | ((std::uint32_t) bytes[1] << 16)
           | ((std::uint32_t) bytes[2] << 8) | (std::uint32_t) bytes[3];
}

std::uint64_t loadU64BE(const std::uint8_t* bytes) noexcept
{
    return ((std::uint64_t) loadU32BE(bytes) << 32)
           | (std::uint64_t) loadU32BE(bytes + 4);
}

void storeU16LE(std::uint8_t* bytes, std::uint32_t number) noexcept
{
    bytes[0] = (std::uint8_t) number;
    bytes[1] = (std::uint8_t) (number >> 8);
}

void storeU32LE(std::uint8_t* bytes, std::uint32_t number) noexcept
{
    bytes[0] = (std::uint8_t) number;
    bytes[1] = (std::uint8_t) (number >> 8);
    bytes[2] = (std::uint8_t) (number >> 16);
    bytes[3] = (std::uint8_t) (number >> 24);
}

void storeU16BE(std::uint8_t* bytes, std::uint32_t number) noexcept
{
    bytes[0] = (std::uint8_t) (number >> 8);
    bytes[1] = (std::uint8_t) number;
}

void storeU32BE(std::uint8_t* bytes, std::uint32_t number) noexcept
{
    bytes[0] = (std::uint8_t) (number >> 24);
    bytes[1] = (std::uint8_t) (number >> 16);
    bytes[2] = (std::uint8_t) (number >> 8);
    bytes[3] = (std::uint8_t) number;
}
} // namespace MakeASound::ByteOrder
