#include <MakeASound/Common/Hash.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>

namespace CoreHashTests
{
using namespace nano;
using MakeASound::fnv1a32;
using MakeASound::fnv1a64;

static_assert(fnv1a32("foobar") == 0xbf9cf968u);
static_assert(fnv1a64("foobar") == 0x85944171f73967e8ull);

auto fnv32Case = test("Core/Hash/fnv1a32MatchesTheReferenceVectors") = []
{
    check(fnv1a32("") == 0x811c9dc5u);
    check(fnv1a32("a") == 0xe40c292cu);
    check(fnv1a32("foobar") == 0xbf9cf968u);
};

auto fnv64Case = test("Core/Hash/fnv1a64MatchesTheReferenceVectors") = []
{
    check(fnv1a64("") == 0xcbf29ce484222325ull);
    check(fnv1a64("a") == 0xaf63dc4c8601ec8cull);
    check(fnv1a64("foobar") == 0x85944171f73967e8ull);
};

auto highBytesCase = test("Core/Hash/charsHashAsTheirUnsignedBytes") = []
{
    auto bytes = std::array<std::uint8_t, 2> {0xff, 0x80};

    check(fnv1a32("\xff\x80") == 0xee1eea4au);
    check(fnv1a32(bytes) == 0xee1eea4au);
    check(fnv1a64("\xff\x80") == 0x0a9a2607b6f6e56aull);
    check(fnv1a64(bytes) == 0x0a9a2607b6f6e56aull);
};
} // namespace CoreHashTests
