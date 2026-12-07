// Version.h: the "a.b.c" parsing AU and AAX pack into shipped integers. Every
// expectation here is what the formats' own parsers answered before they shared it.

#include <MakeASound/Plugin/Core/Version.h>

#include <NanoTest/NanoTest.h>

#include <cstdint>
#include <string_view>

namespace VersionTests
{
using namespace nano;
using namespace MakeASound;

namespace
{
constexpr auto auMajorLimit = uint32_t {0xffff};
constexpr auto aaxMajorLimit = uint32_t {0xff};

uint32_t au(std::string_view version)
{
    return packVersion(parseVersion(version), auMajorLimit);
}

uint32_t aax(std::string_view version)
{
    return packVersion(parseVersion(version), aaxMajorLimit);
}

auto tParse = test("Version/partsAreReadUpToTheThird") = []
{
    check(parseVersion("") == VersionParts {0, 0, 0});
    check(parseVersion("1") == VersionParts {1, 0, 0});
    check(parseVersion("1.2") == VersionParts {1, 2, 0});
    check(parseVersion("1.2.3") == VersionParts {1, 2, 3});
    check(parseVersion("1.2.3.4") == VersionParts {1, 2, 3});
    check(parseVersion("4294967295.1") == VersionParts {4294967295u, 1, 0});
};

auto tBadParts = test("Version/anUnreadablePartIsZero") = []
{
    check(parseVersion("1.x.3") == VersionParts {1, 0, 3});
    check(parseVersion("-1.2.3") == VersionParts {0, 2, 3});
    check(parseVersion("1.-2.3") == VersionParts {1, 0, 3});
    check(parseVersion("+1.2.3") == VersionParts {0, 2, 3});
    check(parseVersion(" 1.2.3") == VersionParts {0, 2, 3});
    check(parseVersion("1..3") == VersionParts {1, 0, 3});
    check(parseVersion("4294967296.1.1") == VersionParts {0, 1, 1});
};

auto tPrefix = test("Version/aPartIsTheNumberAtItsStart") = []
{
    check(parseVersion("1x.2y.3z") == VersionParts {1, 2, 3});
    check(parseVersion("0x10.1.1") == VersionParts {0, 1, 1});
    check(parseVersion("1.2.3-beta") == VersionParts {1, 2, 3});
};

auto tAU = test("Version/auPacksASixteenBitMajor") = []
{
    check(au("") == 0);
    check(au("1") == 0x010000);
    check(au("1.2") == 0x010200);
    check(au("1.2.3") == 0x010203);
    check(au("1.2.3.4") == 0x010203);
    check(au("1.x.3") == 0x010003);
    check(au("-1.2.3") == 0x000203);
    check(au("300.1.1") == 0x012c0101);
    check(au("70000.1.1") == 0xffff0101);
    check(au("4294967295.1.1") == 0xffff0101);
    check(au("4294967296.1.1") == 0x000101);
    check(au("1.256.999") == 0x01ffff);
};

auto tAAX = test("Version/aaxPacksAnEightBitMajor") = []
{
    check(aax("") == 0);
    check(aax("1") == 0x010000);
    check(aax("1.2") == 0x010200);
    check(aax("1.2.3") == 0x010203);
    check(aax("1.2.3.4") == 0x010203);
    check(aax("1.x.3") == 0x010003);
    check(aax("-1.2.3") == 0x000203);
    check(aax("300.1.1") == 0xff0101);
    check(aax("4294967296.1.1") == 0x000101);
    check(aax("1.256.999") == 0x01ffff);
};

auto tString = test("Version/aPackedVersionReadsBack") = []
{
    check(versionString(0) == "0.0.0");
    check(versionString(0x010203) == "1.2.3");
    check(versionString(0xffff0101) == "65535.1.1");
    check(versionString(au("12.34.56")) == "12.34.56");
};
} // namespace
} // namespace VersionTests
