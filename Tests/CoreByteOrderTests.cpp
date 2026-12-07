// MakeASound::ByteOrder: little- and big-endian loads and stores on raw bytes.

#include <MakeASound/Common/ByteOrder.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>

namespace CoreByteOrderTests
{
using namespace nano;
namespace ByteOrder = MakeASound::ByteOrder;

namespace
{
constexpr std::uint8_t sample[] = {0x01, 0x82, 0x03, 0xF4, 0x05, 0x06, 0x87, 0xF8};

static_assert(ByteOrder::loadU16LE(sample) == 0x8201);
static_assert(ByteOrder::loadU16BE(sample) == 0x0182);
static_assert(ByteOrder::loadU32LE(sample) == 0xF4038201u);
static_assert(ByteOrder::loadU32BE(sample) == 0x018203F4u);
static_assert(ByteOrder::loadU64LE(sample) == 0xF8870605F4038201ull);
static_assert(ByteOrder::loadU64BE(sample) == 0x018203F4050687F8ull);

constexpr std::array<std::uint8_t, 4> storedBE(std::uint32_t number)
{
    auto bytes = std::array<std::uint8_t, 4> {};
    ByteOrder::storeU32BE(bytes.data(), number);
    return bytes;
}

constexpr auto expectedBE = std::array<std::uint8_t, 4> {0x12, 0x34, 0x56, 0x78};
static_assert(storedBE(0x12345678u) == expectedBE);

auto loadsCase = test("Core/ByteOrder/Loads") = []
{
    check(ByteOrder::loadU16LE(sample + 2) == 0xF403);
    check(ByteOrder::loadU16BE(sample + 2) == 0x03F4);
    check(ByteOrder::loadU32LE(sample + 4) == 0xF8870605u);
    check(ByteOrder::loadU32BE(sample + 4) == 0x050687F8u);
    check(ByteOrder::loadU64LE(sample) == 0xF8870605F4038201ull);
    check(ByteOrder::loadU64BE(sample) == 0x018203F4050687F8ull);

    const std::uint8_t ones[] = {0xFF, 0xFF, 0xFF, 0xFF};
    check(ByteOrder::loadU32BE(ones) == 0xFFFFFFFFu);
    check((std::int32_t) ByteOrder::loadU32BE(ones) == -1);
};

auto storesCase = test("Core/ByteOrder/Stores") = []
{
    auto bytes = std::array<std::uint8_t, 6> {};

    ByteOrder::storeU16LE(bytes.data(), 0xABCD);
    check(bytes[0] == 0xCD && bytes[1] == 0xAB);

    ByteOrder::storeU16BE(bytes.data(), 0xABCD);
    check(bytes[0] == 0xAB && bytes[1] == 0xCD);

    ByteOrder::storeU32LE(bytes.data() + 1, 0x12345678u);
    check(bytes[1] == 0x78 && bytes[2] == 0x56 && bytes[3] == 0x34
          && bytes[4] == 0x12);

    ByteOrder::storeU32BE(bytes.data() + 1, 0x12345678u);
    check(bytes[1] == 0x12 && bytes[2] == 0x34 && bytes[3] == 0x56
          && bytes[4] == 0x78);
    check(bytes[0] == 0xAB && bytes[5] == 0);

    // A 16-bit store keeps only the low 16 bits.
    ByteOrder::storeU16BE(bytes.data(), 0xFFFF1234u);
    check(bytes[0] == 0x12 && bytes[1] == 0x34);
};

auto roundTripCase = test("Core/ByteOrder/RoundTrip") = []
{
    auto bytes = std::array<std::uint8_t, 4> {};

    for (auto number: {0u, 1u, 0x80000000u, 0xDEADBEEFu, 0xFFFFFFFFu})
    {
        ByteOrder::storeU32LE(bytes.data(), number);
        check(ByteOrder::loadU32LE(bytes.data()) == number);

        ByteOrder::storeU32BE(bytes.data(), number);
        check(ByteOrder::loadU32BE(bytes.data()) == number);
    }
};
} // namespace
} // namespace CoreByteOrderTests
