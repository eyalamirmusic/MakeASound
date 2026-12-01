// The validator library over the CLAP fixture plugins (Tests/HostFixtures): every
// core test passes on the effect and the instrument at strictness 10, the
// larger than prepared block test skips a CLAP plugin as pluginval skips a VST3,
// and the bus tests see the one layout the effect declares.

#include "ValidatorTestHelpers.h"

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>
#include <string_view>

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

bool mentions(const MakeASound::Validator::TestResult& result, std::string_view text)
{
    for (const auto& line: result.messages)
        if (line.find(text) != std::string::npos)
            return true;

    return false;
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

// The bus tests over a CLAP plugin. MakeASound's own CLAP adapter offers
// neither clap.configurable-audio-ports nor clap.audio-ports-config, so the
// effect hosted as CLAP takes only the layout it declares (plan.md, phase 2):
// stereo main buses and a mono sidechain, always on. "Basic bus" lists only
// those counts, cannot disable the sidechain (a warning, since CLAP ports
// cannot be switched off) and restores the layout; "Bus layout processing"
// takes 2 of its 13 layouts (its own, and the same counts asked again with the
// sidechain on), where its VST3 takes 7.
auto tBuses = test("ValidatorCLAP/theBusTestsSeeOnlyTheDeclaredLayout") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, clapFixture("HostFixtureEffect"));
    const auto catalogue = MakeASound::Validator::coreTests();

    auto job = MakeASound::Validator::Job {.test = "Basic bus",
                                           .plugin = plugin,
                                           .options = strictOptions(),
                                           .seed = 42};
    const auto basic = MakeASound::Validator::runJob(job, catalogue, formats);

    if (basic.status != MakeASound::Validator::Status::passed)
        printResult(basic);

    check(basic.status == MakeASound::Validator::Status::passed);
    check(mentions(basic, "\tNamed layouts: Stereo, Mono"));
    check(mentions(basic, "\tDiscrete layouts: Discrete #2, Discrete #1"));
    check(mentions(basic, "Main bus num input channels: 2"));
    check(mentions(basic, "!!! WARNING: Disabling non-main buses failed"));

    job.test = "Bus layout processing";
    const auto processing = MakeASound::Validator::runJob(job, catalogue, formats);

    if (processing.status != MakeASound::Validator::Status::passed)
        printResult(processing);

    check(processing.status == MakeASound::Validator::Status::passed);
    check(mentions(processing, "Layouts tested: 13, accepted by setBusesLayout: 2"));
};

} // namespace ValidatorCLAPTests
