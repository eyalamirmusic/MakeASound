// The validator library over the VST3 fixture plugins (Tests/HostFixtures): every
// core test passes on the effect and the instrument at strictness 10, catches
// the NaN and swapped-state fixtures' bugs and passes the dependent-state one, and
// the Runner's events, skips and errors behave.

#include "ValidatorTestHelpers.h"

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_BROKEN_DIR
#error "MAKEASOUND_HOST_FIXTURE_BROKEN_DIR must name the broken fixtures' folder"
#endif

namespace ValidatorTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Validator;
using namespace ValidatorTestHelpers;

namespace
{
std::string vst3Fixture(const char* name)
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_VST3_DIR)
            / (std::string(name) + ".vst3"))
        .string();
}

std::string brokenFixture(const char* name)
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_BROKEN_DIR)
            / (std::string(name) + ".vst3"))
        .string();
}

Job jobFor(std::string test, const Hosting::PluginDescription& plugin)
{
    return {.test = std::move(test),
            .plugin = plugin,
            .options = strictOptions(),
            .seed = 42};
}
} // namespace

auto tEffect = test("Validator/everyCoreTestPassesOnTheVST3Effect") = []
{
    const auto formats = DefaultFormats();
    const auto results =
        validate(formats, describe(formats, vst3Fixture("HostFixtureEffect")));

    checkAllPass(results);
    check(results.size() == coreTests().size());
};

auto tInstrument = test("Validator/everyCoreTestPassesOnTheVST3Instrument") = []
{
    const auto formats = DefaultFormats();
    checkAllPass(
        validate(formats, describe(formats, vst3Fixture("HostFixtureInstrument"))));
};

auto tNaN = test("Validator/audioProcessingFailsOnAPluginThatOutputsNaN") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, brokenFixture("HostFixtureBrokenNaN"));
    const auto catalogue = coreTests();

    auto result = runJob(jobFor("Audio processing", plugin), catalogue, formats);

    check(result.status == Status::failed);
    check(result.failures > 0);

    auto namesNaN = false;

    for (const auto& line: result.messages)
        if (line.find("NaN samples out") != std::string::npos)
            namesNaN = true;

    check(namesNaN);

    // The same plugin's other tests have nothing to find.
    check(runJob(jobFor("Plugin info", plugin), catalogue, formats).status
          == Status::passed);
};

// pluginval's semantics: a parameter that follows another on a load, or one
// never persisted, is back where it was after a restore, and passes.
auto tDependentState =
    test("Validator/stateRestorationPassesAPluginWithDependentParameters") = []
{
    const auto formats = DefaultFormats();
    const auto plugin =
        describe(formats, brokenFixture("HostFixtureDependentState"));
    const auto catalogue = coreTests();

    for (auto strictness: {6, 8, 10})
    {
        for (auto seed: {1, 7, 42})
        {
            auto job = jobFor("Plugin state restoration", plugin);
            job.options.strictness = strictness;
            job.seed = seed;

            const auto result = runJob(job, catalogue, formats);

            if (result.status != Status::passed)
                printResult(result);

            check(result.status == Status::passed);
        }
    }

    checkAllPass(validate(formats, plugin));
};

// A load that swaps two values fails from strictness 8, where the state saved
// after a restore must match the one restored; below 8 it passes, as under
// pluginval, whose per-parameter check any load that depends only on the
// state passes.
auto tBrokenState =
    test("Validator/stateRestorationFailsAPluginWhoseLoadSwapsValues") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, brokenFixture("HostFixtureBrokenState"));
    const auto catalogue = coreTests();

    for (auto strictness: {8, 10})
    {
        auto job = jobFor("Plugin state restoration", plugin);
        job.options.strictness = strictness;

        const auto result = runJob(job, catalogue, formats);
        check(result.status == Status::failed);
        check(result.failures > 0);

        auto namesState = false;

        for (const auto& line: result.messages)
            if (line.find("byte-identical") != std::string::npos)
                namesState = true;

        check(namesState);
    }

    auto lenient = jobFor("Plugin state restoration", plugin);
    lenient.options.strictness = 6;
    check(runJob(lenient, catalogue, formats).status == Status::passed);

    // The plain state test expects nothing of the values, as pluginval's.
    check(runJob(jobFor("Plugin state", plugin), catalogue, formats).status
          == Status::passed);
};

auto tEvents = test("Validator/theRunnersEventsFoldIntoItsResult") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureEffect"));
    auto events = Vector<Event>();

    const auto result = runJob(jobFor("Plugin info", plugin),
                               coreTests(),
                               formats,
                               [&](const Event& event) { events.add(event); });

    check(events.size() >= 3);
    check(events.front().kind == EventKind::started);
    check(events.front().seed == 42);
    check(events.back().kind == EventKind::finished);
    check(events.back().status == Status::passed);

    auto rebuilt = ResultBuilder();

    for (const auto& event: events)
        rebuilt.add(event);

    check(rebuilt.isFinished());
    check(rebuilt.result().status == result.status);
    check(rebuilt.result().messages.size() == result.messages.size());
    check(rebuilt.result().passes == result.passes);
    check(result.seed == 42);
    check(result.passes > 0);
};

auto tSkipsAndErrors = test("Validator/skippedAndUnknownTestsLoadNothing") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureEffect"));
    const auto catalogue = coreTests();

    auto low = jobFor("Allocations during process", plugin);
    low.options.strictness = 5;
    auto lowResult = runJob(low, catalogue, formats);
    check(lowResult.status == Status::skipped);
    check(!lowResult.messages.empty());

    auto disabled = jobFor("Plugin state", plugin);
    disabled.options.disabledTests = {"Plugin state"};
    check(runJob(disabled, catalogue, formats).status == Status::skipped);

    check(runJob(jobFor("No Such Test", plugin), catalogue, formats).status
          == Status::error);

    // A plugin that cannot load is an error, not a failure.
    auto missing = plugin;
    missing.path += ".missing";
    check(runJob(jobFor("Plugin info", missing), catalogue, formats).status
          == Status::error);
};

auto tReport = test("Validator/aRunOverTheFixturesReportsEveryResult") = []
{
    const auto formats = DefaultFormats();
    const auto effect = describe(formats, vst3Fixture("HostFixtureEffect"));
    const auto broken = describe(formats, brokenFixture("HostFixtureBrokenNaN"));

    auto report = RunReport();
    report.options = strictOptions();
    report.options.strictness = 3;
    report.startTime = currentTimestamp();

    const auto catalogue = coreTests();

    for (const auto& job: planJobs(catalogue, {effect, broken}, report.options))
        report.reportFor(job.plugin).results.add(runJob(job, catalogue, formats));

    check(report.plugins.size() == 2);

    const auto clean = summarise(report.plugins[0].results);
    const auto bad = summarise(report.plugins[1].results);
    check(clean.failed == 0 && clean.errors == 0 && clean.passed == clean.tests);
    check(bad.failed == 1);

    const auto xml = toJUnitXml(report);
    check(xml.find("failures=\"1\"") != std::string::npos);
    check(toTextLog(report).find("Audio processing: failed") != std::string::npos);
};

} // namespace ValidatorTests
