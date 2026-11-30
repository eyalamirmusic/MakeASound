// The validator library over the CLAP fixture plugins (Tests/HostFixtures): every
// core test passes on the effect and the instrument at strictness 10, and the
// larger than prepared block test skips a CLAP plugin as pluginval skips a VST3.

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

// CLAP bounds every block by activate's max_frames_count, so the larger than
// prepared block test takes pluginval's skip for a CLAP plugin too, and logs it.
auto tLargerBlock =
    test("ValidatorCLAP/theLargerThanPreparedBlockTestSkipsCLAP") = []
{
    const auto formats = DefaultFormats();
    const auto results =
        validate(formats, describe(formats, clapFixture("HostFixtureEffect")));
    const auto* result = resultNamed(
        results, "Process called with a larger than prepared block size");

    check(result != nullptr);

    if (result == nullptr)
        return;

    check(result->status == MakeASound::Validator::Status::passed);

    auto logged = false;

    for (const auto& line: result->messages)
        if (line.find("INFO: Skipping test for plugin format") != std::string::npos)
            logged = true;

    check(logged);
};

} // namespace ValidatorCLAPTests
