// The validator library over the CLAP fixture plugins (Tests/HostFixtures): every
// core test passes on the effect and the instrument at strictness 10.

#include "ValidatorTestHelpers.h"

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_CLAP_DIR
#error "MAKEASOUND_HOST_FIXTURE_CLAP_DIR must name the fixtures' CLAP folder"
#endif

namespace ValidatorCLAPTests
{
using namespace nano;
using namespace ValidatorTestHelpers;

namespace
{
std::string clapFixture(const char* name)
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_CLAP_DIR)
            / (std::string(name) + ".clap"))
        .string();
}
} // namespace

auto tEffect = test("ValidatorCLAP/everyCoreTestPassesOnTheCLAPEffect") = []
{
    const auto formats = DefaultFormats();
    checkAllPass(
        validate(formats, describe(formats, clapFixture("HostFixtureEffect"))));
};

auto tInstrument = test("ValidatorCLAP/everyCoreTestPassesOnTheCLAPInstrument") = []
{
    const auto formats = DefaultFormats();
    checkAllPass(
        validate(formats, describe(formats, clapFixture("HostFixtureInstrument"))));
};

} // namespace ValidatorCLAPTests
