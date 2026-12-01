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

#ifndef MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR
#error "MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR must name the programs fixture's folder"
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

std::string programsFixture()
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR) / "CLAP"
            / "HostFixturePrograms.clap")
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

// "Plugin programs" over the CLAP programs fixture: its three presets of kind
// PLUGIN are the programs, named and loaded five times. CLAP cannot ask which
// preset a fresh instance is on (a host knows only what it loaded, or what the
// plugin reported loading), so the starting program is -1 and the test ends
// with pluginval's warning rather than a reset, as pluginval would log it for a
// plugin answering -1. Every core test passes on it.
auto tPrograms = test("ValidatorCLAP/pluginProgramsLoadsEachPreset") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, programsFixture());
    const auto catalogue = MakeASound::Validator::coreTests();

    auto job = MakeASound::Validator::Job {.test = "Plugin programs",
                                           .plugin = plugin,
                                           .options = strictOptions(),
                                           .seed = 42};
    job.options.verbose = true;
    const auto result = MakeASound::Validator::runJob(job, catalogue, formats);

    if (result.status != MakeASound::Validator::Status::passed)
        printResult(result);

    check(result.status == MakeASound::Validator::Status::passed);
    check(mentions(result, "Num programs: 3"));
    check(mentions(result, "Program 0 name: Unity"));
    check(mentions(result, "Program 2 name: Quiet"));
    check(mentions(result, "Changing program to: "));
    check(
        mentions(result, "!!! WARNING: Current program is -1... Is this correct?"));
    check(!mentions(result, "Resetting program to: "));

    checkAllPass(validate(formats, plugin));
};

} // namespace ValidatorCLAPTests
