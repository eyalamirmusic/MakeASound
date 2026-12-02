// The validator library over the VST3 fixture plugins (Tests/HostFixtures): every
// core test passes on the effect and the instrument at strictness 10, catches
// the NaN, swapped-state, raw-switch, locale and NaN-under-automation fixtures'
// bugs and passes the dependent-state one, lists and processes the effect's bus
// layouts, names and changes the programs fixture's programs, and the Runner's
// events, skips and errors behave.

#include "ValidatorTestHelpers.h"

#include <MakeASound/Validator/EventLoopPump.h>
#include <MakeASound/Validator/TimedRounds.h>
#include <NanoTest/NanoTest.h>
#include <eacp/Core/Threads/EventLoop.h>

#include <chrono>
#include <clocale>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR
#error "MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR must name the programs fixture's folder"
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

std::string programsFixture()
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR) / "VST3"
            / "HostFixturePrograms.vst3")
        .string();
}

std::string brokenFixture(const char* name)
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_BROKEN_DIR)
            / (std::string(name) + ".vst3"))
        .string();
}

// Whether any of `result`'s messages holds `text`.
bool mentions(const TestResult& result, std::string_view text)
{
    for (const auto& line: result.messages)
        if (line.find(text) != std::string::npos)
            return true;

    return false;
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
    check(results.size() == coreTests().size() - editorTests().size() + 1);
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

// A parameter that follows another on a load, or one never persisted, is back
// where it was after a restore, and passes.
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
// after a restore must match the one restored; below 8 it passes, since the
// per-parameter check passes any load that depends only on the state.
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
            if (line.find("the state saved after a restore differs")
                != std::string::npos)
                namesState = true;

        check(namesState);
    }

    auto lenient = jobFor("Plugin state restoration", plugin);
    lenient.options.strictness = 6;
    check(runJob(lenient, catalogue, formats).status == Status::passed);

    // The plain state test expects nothing of the values.
    check(runJob(jobFor("Plugin state", plugin), catalogue, formats).status
          == Status::passed);
};

// "Discrete parameter state restoration" on a switch that keeps a value between
// its steps through a load of the same step: it fails, naming the switch alone
// (the fixture's choice and bool pass), from strictness 8, with or without the
// earlier state tests' replay. "Plugin state restoration" passes it.
auto tBrokenDiscrete =
    test("Validator/discreteStateRestorationFailsASwitchKeepingRawValues") = []
{
    const auto formats = DefaultFormats();
    const auto plugin =
        describe(formats, brokenFixture("HostFixtureBrokenDiscrete"));
    const auto catalogue = coreTests();
    const auto name = std::string("Discrete parameter state restoration");

    for (auto strictness: {8, 10})
    {
        for (auto seed: {1, 7, 42})
        {
            auto job = jobFor(name, plugin);
            job.options.strictness = strictness;
            job.seed = seed;

            const auto result = runJob(job, catalogue, formats);

            if (result.status != Status::failed || result.failures != 1)
                printResult(result);

            check(result.status == Status::failed);
            check(result.failures == 1);
            check(result.passes == 2);
            check(mentions(result, "\"Raw Switch\""));

            auto restoration = jobFor("Plugin state restoration", plugin);
            restoration.options.strictness = strictness;
            restoration.seed = seed;
            check(runJob(restoration, catalogue, formats).status
                  == Status::passed);
        }
    }

    auto alone = jobFor(name, plugin);
    alone.options.disabledTests = {"Plugin state", "Plugin state restoration"};
    check(runJob(alone, catalogue, formats).status == Status::failed);

    auto low = jobFor(name, plugin);
    low.options.strictness = 7;
    check(runJob(low, catalogue, formats).status == Status::skipped);
};

// The discrete test passes every clean fixture: a parameter that follows
// another, or one never persisted, is continuous there and not its business.
auto tCleanDiscrete =
    test("Validator/discreteStateRestorationPassesTheCleanFixtures") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();

    for (const auto& path: {vst3Fixture("HostFixtureEffect"),
                            vst3Fixture("HostFixtureInstrument"),
                            brokenFixture("HostFixtureDependentState"),
                            brokenFixture("HostFixtureBrokenState")})
    {
        const auto plugin = describe(formats, path);

        for (auto seed: {1, 42})
        {
            auto job = jobFor("Discrete parameter state restoration", plugin);
            job.seed = seed;

            const auto result = runJob(job, catalogue, formats);

            if (result.status != Status::passed)
                printResult(result);

            check(result.status == Status::passed);
        }
    }
};

// "Plugin state restoration" replays "Plugin state"'s values only when "Plugin
// state" is part of the run. Disabled, the instance never held them, so a
// parameter the state does not hold and a load leaves alone (DependentState's
// Macro) reads its default before the restore and the value set after: it
// fails (unless the value set is within 0.1 of the default). Run, it passes.
// At 6, so the byte comparison (which the state saved with Macro moved fails as
// well) stays out of the count.
auto tReplayOnlyWhenRun =
    test("Validator/stateRestorationReplaysPluginStateOnlyWhenItRuns") = []
{
    const auto formats = DefaultFormats();
    const auto plugin =
        describe(formats, brokenFixture("HostFixtureDependentState"));
    const auto catalogue = coreTests();
    auto failedSeeds = 0;

    for (auto seed: {1, 7, 42, 2026})
    {
        auto job = jobFor("Plugin state restoration", plugin);
        job.options.strictness = 6;
        job.seed = seed;
        check(runJob(job, catalogue, formats).status == Status::passed);

        job.options.disabledTests = {"Plugin state"};
        const auto result = runJob(job, catalogue, formats);

        if (result.status == Status::failed)
        {
            ++failedSeeds;
            check(result.failures == 1);
            check(mentions(result, "\"Macro\""));
        }
    }

    check(failedSeeds > 0);
};

// The parameter tests are in the catalogue under their names and levels, after
// the state tests and before the allocation check.
auto tParameterCatalogue =
    test("Validator/theParameterTestsAreCataloguedAtTheirLevels") = []
{
    const auto catalogue = coreTests();
    const auto* automation = findTest(catalogue, "Automation");
    const auto* parameters = findTest(catalogue, "Parameters");
    const auto* threadSafety = findTest(catalogue, "Parameter thread safety");

    check(automation != nullptr && automation->level == 3);
    check(parameters != nullptr && parameters->level == 7);
    check(threadSafety != nullptr && threadSafety->level == 7);

    if (automation == nullptr || parameters == nullptr || threadSafety == nullptr)
        return;

    check(automation > findTest(catalogue, "Discrete parameter state restoration"));
    check(threadSafety < findTest(catalogue, "Allocations during process"));

    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureEffect"));
    auto low = jobFor("Parameter thread safety", plugin);
    low.options.strictness = 6;
    check(runJob(low, catalogue, formats).status == Status::skipped);
};

// The catalogue's order: the basic tests in registration order, then the
// locale, bus, editor and extreme tests. "Automatable Parameters" belongs after
// "Automation" and "Fuzz parameters" last, which this order does not yet
// follow. "Editor DPI Awareness" exists on Windows alone, as JUCE builds it.
auto tCatalogueOrder = test("Validator/theCoreTestsKeepTheirOrder") = []
{
    auto expected = Vector<std::string> {
        "Open plugin (cold)",
        "Open plugin (warm)",
        "Plugin info",
        "Plugin programs",
        "Editor",
        "Open editor whilst processing",
        "Plugin state",
        "Automatable Parameters",
        "Audio processing",
        "Non-releasing audio processing",
        "Fuzz parameters",
        "Plugin state restoration",
        "Discrete parameter state restoration",
        "Automation",
        "Editor Automation",
        "Parameters",
        "Background thread state",
        "Parameter thread safety",
        "Ensuring that the locale does not change during execution",
        "Basic bus",
        "Bus layout processing",
        "Editor stress"};

    if (hasDpiAwarenessTest())
        expected.add("Editor DPI Awareness");

    expected.add("Allocations during process");
    expected.add("Process called with a larger than prepared block size");

    auto names = Vector<std::string>();

    for (const auto& entry: coreTests())
        names.add(entry.name);

    check(names == expected);
};

// A plugin whose output goes NaN under some parameter values: "Automation",
// which processes under random values and checks the output, fails at every
// strictness it runs at and over several seeds; the processing tests that
// never move a parameter, and those that expect nothing of the output, pass.
auto tBrokenAutomation =
    test("Validator/automationFailsAPluginThatGoesNaNUnderSomeValues") = []
{
    const auto formats = DefaultFormats();
    const auto plugin =
        describe(formats, brokenFixture("HostFixtureBrokenAutomation"));
    const auto catalogue = coreTests();

    for (auto strictness: {3, 5, 10})
    {
        for (auto seed: {1, 7, 42})
        {
            auto job = jobFor("Automation", plugin);
            job.options.strictness = strictness;
            job.seed = seed;

            const auto result = runJob(job, catalogue, formats);

            if (result.status != Status::failed)
                printResult(result);

            check(result.status == Status::failed);
            check(mentions(result, "NaN samples out under automation"));
        }
    }

    for (const auto* name: {"Audio processing",
                            "Fuzz parameters",
                            "Parameters",
                            "Parameter thread safety"})
    {
        const auto result = runJob(jobFor(name, plugin), catalogue, formats);

        if (result.status != Status::passed)
            printResult(result);

        check(result.status == Status::passed);
    }

    // Across the whole run, Automation is the one failure.
    auto failed = 0;

    for (const auto& result: validate(formats, plugin))
        if (result.status == Status::failed)
            failed += result.test == "Automation" ? 1 : 100;

    check(failed == 1);
};

// The NaN fixture outputs a NaN in every block, sub-blocks included.
auto tAutomationNaN = test("Validator/automationFailsAPluginThatOutputsNaN") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, brokenFixture("HostFixtureBrokenNaN"));

    const auto result = runJob(jobFor("Automation", plugin), coreTests(), formats);
    check(result.status == Status::failed);
    check(mentions(result, "NaN samples out under automation"));
};

// The three parameter tests pass every clean fixture and every other broken
// one but the NaN fixture, over two seeds, at 10.
auto tCleanParameterTests =
    test("Validator/theParameterTestsPassTheOtherFixtures") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();

    for (const auto& path: {vst3Fixture("HostFixtureEffect"),
                            vst3Fixture("HostFixtureInstrument"),
                            brokenFixture("HostFixtureDependentState"),
                            brokenFixture("HostFixtureBrokenState"),
                            brokenFixture("HostFixtureBrokenDiscrete")})
    {
        const auto plugin = describe(formats, path);

        for (const auto* name:
             {"Automation", "Parameters", "Parameter thread safety"})
        {
            for (auto seed: {1, 42})
            {
                auto job = jobFor(name, plugin);
                job.seed = seed;

                const auto result = runJob(job, catalogue, formats);

                if (result.status != Status::passed)
                    printResult(result);

                check(result.status == Status::passed);
            }
        }
    }
};

// "Non-releasing audio processing": a prepare at every spec with no
// release between them, which the NaN fixture fails and the clean ones pass
// (every core test does, above); below strictness 6 it does not run.
auto tNonReleasing =
    test("Validator/nonReleasingAudioProcessingFailsOnAPluginThatOutputsNaN") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();
    const auto name = std::string("Non-releasing audio processing");
    const auto broken = describe(formats, brokenFixture("HostFixtureBrokenNaN"));

    const auto result = runJob(jobFor(name, broken), catalogue, formats);
    check(result.status == Status::failed);
    check(mentions(result, "NaN samples out"));

    // Every spec is logged, the first included, which a VST3 runs on from the
    // first prepare.
    check(mentions(result, "Testing with sample rate 44100 and block size 64"));
    check(mentions(result, "Testing with sample rate 96000 and block size 512"));

    for (const auto& path:
         {vst3Fixture("HostFixtureEffect"), vst3Fixture("HostFixtureInstrument")})
    {
        const auto clean =
            runJob(jobFor(name, describe(formats, path)), catalogue, formats);

        if (clean.status != Status::passed)
            printResult(clean);

        check(clean.status == Status::passed);
    }

    auto low = jobFor(name, broken);
    low.options.strictness = 5;
    check(runJob(low, catalogue, formats).status == Status::skipped);
};

// "Process called with a larger than prepared block size": every format here
// bounds its blocks by the prepared size, so the test logs that it skips and
// passes.
auto tLargerBlock =
    test("Validator/theLargerThanPreparedBlockTestSkipsEveryFormatHere") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();
    const auto name =
        std::string("Process called with a larger than prepared block size");

    // Even on the NaN fixture: nothing is processed.
    for (const auto& path:
         {vst3Fixture("HostFixtureEffect"), brokenFixture("HostFixtureBrokenNaN")})
    {
        const auto result =
            runJob(jobFor(name, describe(formats, path)), catalogue, formats);
        check(result.status == Status::passed);
        check(mentions(result, "INFO: Skipping test for plugin format"));
    }

    auto low = jobFor(name, describe(formats, vst3Fixture("HostFixtureEffect")));
    low.options.strictness = 7;
    check(runJob(low, catalogue, formats).status == Status::skipped);
};

// "Audio processing" releases the plugin before every prepare and
// logs every spec, the first included; the NaN fixture fails it at each one.
auto tAudioProcessingSpecs =
    test("Validator/audioProcessingLogsEverySpecItPreparesAfterARelease") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();

    for (const auto& path:
         {vst3Fixture("HostFixtureEffect"), vst3Fixture("HostFixtureInstrument")})
    {
        const auto result = runJob(
            jobFor("Audio processing", describe(formats, path)), catalogue, formats);

        if (result.status != Status::passed)
            printResult(result);

        check(result.status == Status::passed);
        check(mentions(result, "Testing with sample rate 44100 and block size 64"));
        check(mentions(result, "Testing with sample rate 96000 and block size 512"));
    }

    const auto broken =
        runJob(jobFor("Audio processing",
                      describe(formats, brokenFixture("HostFixtureBrokenNaN"))),
               catalogue,
               formats);
    check(broken.status == Status::failed);
    check(mentions(broken, "NaN samples out at 44100 Hz, 64 samples"));
    check(mentions(broken, "NaN samples out at 96000 Hz, 512 samples"));
};

// The bus tests are in the catalogue under their names and level, after the
// locale test and before the allocation check, and do not run below 4.
auto tBusCatalogue = test("Validator/theBusTestsAreCataloguedAtTheirLevel") = []
{
    const auto catalogue = coreTests();
    const auto* basic = findTest(catalogue, "Basic bus");
    const auto* processing = findTest(catalogue, "Bus layout processing");

    check(basic != nullptr && basic->level == 4);
    check(processing != nullptr && processing->level == 4);

    if (basic == nullptr || processing == nullptr)
        return;

    check(basic < processing);
    check(basic > findTest(catalogue,
                           "Ensuring that the locale does not change during "
                           "execution"));
    check(processing < findTest(catalogue, "Allocations during process"));

    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureEffect"));

    for (const auto* name: {"Basic bus", "Bus layout processing"})
    {
        auto low = jobFor(name, plugin);
        low.options.strictness = 3;
        check(runJob(low, catalogue, formats).status == Status::skipped);
    }
};

// "Basic bus" over the VST3 effect, whose main buses take one or two channels
// (in equal to out) and whose sidechain, shipped off, takes none to two: each
// input bus lists mono and stereo, the output mono and stereo; enabling every
// bus and disabling the sidechain both work, and the starting layout comes
// back. The instrument has no input and takes only its stereo output.
auto tBasicBus = test("Validator/basicBusListsTheLayoutsTheBusesTake") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();

    const auto effect = runJob(
        jobFor("Basic bus", describe(formats, vst3Fixture("HostFixtureEffect"))),
        catalogue,
        formats);

    if (effect.status != Status::passed)
        printResult(effect);

    check(effect.status == Status::passed);
    check(effect.failures == 0);
    check(mentions(effect, "Inputs:"));
    check(mentions(effect, "\tNamed layouts: Mono, Stereo, Mono, Stereo"));
    check(mentions(effect,
                   "\tDiscrete layouts: Discrete #1, Discrete #2, Discrete #1, "
                   "Discrete #2"));
    check(mentions(effect, "Outputs:"));
    check(mentions(effect, "\tNamed layouts: Mono, Stereo"));
    check(mentions(effect, "Main bus num input channels: 2"));
    check(mentions(effect, "Main bus num output channels: 2"));
    check(!mentions(effect, "WARNING"));

    const auto instrument = runJob(
        jobFor("Basic bus", describe(formats, vst3Fixture("HostFixtureInstrument"))),
        catalogue,
        formats);

    if (instrument.status != Status::passed)
        printResult(instrument);

    check(instrument.status == Status::passed);
    check(mentions(instrument, "\tNamed layouts: None"));
    check(mentions(instrument, "\tNamed layouts: Stereo"));
    check(mentions(instrument, "\tDiscrete layouts: Discrete #2"));
    check(mentions(instrument, "Main bus num input channels: 0"));
};

// "Bus layout processing" over the VST3 fixtures: the effect's three buses give
// its own layout and 12 combinations (the main buses never off), of which it
// takes its own and the 6 with the main buses equal; the instrument's one
// output gives its own and mono and stereo, of which it takes stereo twice.
// Each layout taken is processed; the plugin passes by surviving them, the
// NaN fixture too, since the test checks no sample.
auto tBusLayoutProcessing =
    test("Validator/busLayoutProcessingTriesEveryMonoStereoOrOffCombination") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();

    auto job = jobFor("Bus layout processing",
                      describe(formats, vst3Fixture("HostFixtureEffect")));
    job.options.verbose = true;
    const auto effect = runJob(job, catalogue, formats);

    if (effect.status != Status::passed)
        printResult(effect);

    check(effect.status == Status::passed);
    check(mentions(effect, "Total candidate layouts to test: 13"));
    check(mentions(effect, "Layouts tested: 13, accepted by setBusesLayout: 7"));
    check(mentions(effect, "Trying layout: in [Stereo, Disabled] out [Stereo]"));
    check(mentions(effect, "Trying layout: in [Mono, Stereo] out [Mono]"));
    check(mentions(effect, "setBusesLayout() rejected the layout"));
    check(!mentions(effect, "prepare() kept the layout"));

    const auto instrument =
        runJob(jobFor("Bus layout processing",
                      describe(formats, vst3Fixture("HostFixtureInstrument"))),
               catalogue,
               formats);

    if (instrument.status != Status::passed)
        printResult(instrument);

    check(instrument.status == Status::passed);
    check(mentions(instrument, "Layouts tested: 3, accepted by setBusesLayout: 2"));

    const auto broken =
        runJob(jobFor("Bus layout processing",
                      describe(formats, brokenFixture("HostFixtureBrokenNaN"))),
               catalogue,
               formats);
    check(broken.status == Status::passed);
};

// The locale check, without the editor: a plugin whose creation changes
// the C locale fails it, every time (each job loads its own instance), and the
// test sets the locale back after; the fixture's other tests have nothing to
// find. Its scan here changes the locale too, and is set back (describe).
auto tLocale = test("Validator/theLocaleTestFailsAPluginThatChangesTheLocale") = []
{
    const auto startup = std::string(std::setlocale(LC_ALL, nullptr));
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();
    const auto name =
        std::string("Ensuring that the locale does not change during execution");
    const auto plugin = describe(formats, brokenFixture("HostFixtureBrokenLocale"));

    for (auto run = 0; run < 2; ++run)
    {
        const auto result = runJob(jobFor(name, plugin), catalogue, formats);

        if (result.status != Status::failed)
            printResult(result);

        check(result.status == Status::failed);
        check(result.failures == 1);
        check(mentions(result, "Plugin changed locale"));
        check(mentions(result, "INFO: Startup Locale: [" + startup + "]"));
        check(std::string(std::setlocale(LC_ALL, nullptr)) == startup,
              "the test sets the startup locale back");
    }

    check(runJob(jobFor("Audio processing", plugin), catalogue, formats).status
          == Status::passed);

    // Across the whole run at 10, the parameter tests included, the locale test
    // is the one failure.
    auto failed = 0;

    for (const auto& result: validate(formats, plugin))
        if (result.status == Status::failed)
            failed += result.test == name ? 1 : 100;

    check(failed == 1);

    // The clean fixtures leave the locale alone.
    std::setlocale(LC_ALL, startup.c_str());

    for (const auto& path:
         {vst3Fixture("HostFixtureEffect"), vst3Fixture("HostFixtureInstrument")})
    {
        const auto result =
            runJob(jobFor(name, describe(formats, path)), catalogue, formats);
        check(result.status == Status::passed);
        check(!mentions(result, "already changed"));
    }
};

// Several plugins in one process, as Stressor's in-process mode runs them:
// the locale-changing fixture's change is set back after each of its jobs, so
// only its own locale test fails, the clean effect passes everything, in either
// order and interleaved, and the process ends under its startup locale.
auto tLocaleMixed =
    test("Validator/aLocaleChangeDoesNotLeakIntoAnotherPluginInProcess") = []
{
    const auto startup = std::string(std::setlocale(LC_ALL, nullptr));
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();
    const auto name =
        std::string("Ensuring that the locale does not change during execution");
    const auto broken = describe(formats, brokenFixture("HostFixtureBrokenLocale"));
    const auto clean = describe(formats, vst3Fixture("HostFixtureEffect"));

    check(std::string(std::setlocale(LC_ALL, nullptr)) == startup,
          "the scans set the locale back");

    // A job that loads the fixture and leaves the locale alone itself.
    runJob(jobFor("Audio processing", broken), catalogue, formats);
    check(std::string(std::setlocale(LC_ALL, nullptr)) == startup,
          "runJob sets the locale back after each job");

    auto runOrder =
        [&](const Vector<Hosting::PluginDescription>& plugins, bool shuffled)
    {
        auto options = strictOptions();
        options.randomise = shuffled;
        auto brokenResults = Vector<TestResult>();
        auto cleanResults = Vector<TestResult>();

        for (const auto& job: planJobs(catalogue, plugins, options))
        {
            auto result = runJob(job, catalogue, formats);
            const auto isBroken = job.plugin.path == broken.path;
            (isBroken ? brokenResults : cleanResults).add(std::move(result));
        }

        checkAllPass(cleanResults);
        check(!cleanResults.empty());

        for (const auto& result: cleanResults)
            check(!mentions(result, "already changed"));

        auto failed = 0;

        for (const auto& result: brokenResults)
            if (result.status == Status::failed)
                failed += result.test == name ? 1 : 100;

        check(failed == 1);
        check(std::string(std::setlocale(LC_ALL, nullptr)) == startup,
              "the process ends under its startup locale");
    };

    runOrder({broken, clean}, false);
    runOrder({clean, broken}, false);
    runOrder({broken, clean}, true);

    // A locale already changed before the load (here by an unguarded scan) is
    // logged, and a plugin that leaves it alone passes.
    formats.scanTarget(brokenFixture("HostFixtureBrokenLocale"));
    const auto leaked = std::string(std::setlocale(LC_ALL, nullptr));

    if (leaked != startup)
    {
        const auto result = runJob(jobFor(name, clean), catalogue, formats);

        if (result.status != Status::passed)
            printResult(result);

        check(result.status == Status::passed);
        check(mentions(result, "already changed"));
        check(mentions(result, "INFO: Startup Locale: [" + startup + "]"));
    }

    std::setlocale(LC_ALL, startup.c_str());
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
    // "Audio processing" and "Automation", both level 3, see the NaN.
    check(bad.failed == 2);

    const auto xml = toJUnitXml(report);
    check(xml.find("failures=\"2\"") != std::string::npos);
    check(toTextLog(report).find("Audio processing: failed") != std::string::npos);
};

// "Plugin programs" is in the catalogue under its name and level, right after
// "Plugin info", and does not run below 2.
auto tProgramsCatalogue =
    test("Validator/pluginProgramsIsCataloguedAtItsLevel") = []
{
    const auto catalogue = coreTests();
    const auto* programs = findTest(catalogue, "Plugin programs");
    const auto* info = findTest(catalogue, "Plugin info");

    check(programs != nullptr && programs->level == 2);
    check(programs != nullptr && info != nullptr && programs == info + 1);

    const auto formats = DefaultFormats();
    auto low = jobFor("Plugin programs",
                      describe(formats, vst3Fixture("HostFixtureEffect")));
    low.options.strictness = 1;
    check(runJob(low, catalogue, formats).status == Status::skipped);
};

// "Plugin programs" over the VST3 programs fixture, verbose: three programs
// named, five changes and the starting one back, each logged; over
// the effect, which has none, only the count and the names line.
auto tPrograms = test("Validator/pluginProgramsNamesAndChangesEveryProgram") = []
{
    const auto formats = DefaultFormats();
    const auto catalogue = coreTests();

    auto job = jobFor("Plugin programs", describe(formats, programsFixture()));
    job.options.verbose = true;
    const auto programs = runJob(job, catalogue, formats);

    if (programs.status != Status::passed)
        printResult(programs);

    check(programs.status == Status::passed);
    check(programs.failures == 0);
    check(mentions(programs, "Num programs: 3"));
    check(mentions(programs, "Program 0 name: Unity"));
    check(mentions(programs, "Program 1 name: Half"));
    check(mentions(programs, "Program 2 name: Quiet"));
    check(mentions(programs, "All program names checked"));
    check(mentions(programs, "Changing program"));
    check(mentions(programs, "Resetting program to: 0"));
    check(!mentions(programs, "WARNING"));

    auto changes = 0;

    for (const auto& line: programs.messages)
        if (line.find("Changing program to: ") != std::string::npos)
            ++changes;

    check(changes == 5);

    // Not verbose: no names and no changes, the count and the summary only.
    job.options.verbose = false;
    const auto quiet = runJob(job, catalogue, formats);
    check(quiet.status == Status::passed);
    check(mentions(quiet, "Num programs: 3"));
    check(!mentions(quiet, "Program 0 name"));
    check(!mentions(quiet, "Changing program to: "));

    const auto effect =
        runJob(jobFor("Plugin programs",
                      describe(formats, vst3Fixture("HostFixtureEffect"))),
               catalogue,
               formats);
    check(effect.status == Status::passed);
    check(mentions(effect, "Num programs: 0"));
    check(mentions(effect, "All program names checked"));
    check(!mentions(effect, "Changing program"));
};

// Every core test passes on the programs fixture, whose program-change
// parameter the parameter and state tests move like any other.
auto tProgramsAll = test("Validator/everyCoreTestPassesOnTheVST3Programs") = []
{
    const auto formats = DefaultFormats();
    checkAllPass(validate(formats, describe(formats, programsFixture())));
};

// A run that cannot show editors (no EditorSupport, as on a machine with no
// display) treats every plugin as one with no editor: every editor test passes
// and says why it opened
// nothing, and "Editor Automation" and "Background thread state" still set
// their values and restore their state.
auto tNoEditorSupport =
    test("Validator/theEditorTestsPassWithoutEditorSupport") = []
{
    const auto formats = DefaultFormats();

    for (const auto& path:
         {vst3Fixture("HostFixtureEffect"), vst3Fixture("HostFixtureInstrument")})
    {
        const auto results =
            runEditorTests(formats, describe(formats, path), EditorSupport());

        check(results.size() == editorTests().size());

        for (const auto& result: results)
        {
            if (result.status != Status::passed)
                printResult(result);

            check(result.status == Status::passed);
            check(mentions(result, "INFO: No editor is opened: this run has no "
                                   "editor support"));
        }

        const auto* stress = resultNamed(results, "Editor stress");
        check(stress != nullptr && !mentions(*stress, "Testing opening Editor"));
    }
};

// --skip-gui-tests leaves every editor test out of a run;
// one asked for anyway is skipped with the reason. The locale test still runs
// then, without its editor half.
auto tSkipGuiTests = test("Validator/skipGuiTestsLeavesOutEveryEditorTest") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureInstrument"));
    const auto catalogue = coreTests();
    auto options = strictOptions();
    check(options.skipGuiTests);

    auto guiJobs = [&]
    {
        auto count = 0;

        for (const auto& job: planJobs(catalogue, {plugin}, options))
            count += findTest(catalogue, job.test)->needsGui ? 1 : 0;

        return count;
    };

    check(guiJobs() == 0);

    options.skipGuiTests = false;
    check(guiJobs() == editorTests().size() - 1);

    const auto editor = runJob(jobFor("Editor", plugin), catalogue, formats);
    check(editor.status == Status::skipped);
    check(mentions(editor, "GUI tests are skipped"));

    auto locale =
        jobFor("Ensuring that the locale does not change during execution", plugin);
    locale.options.verbose = true;

    const auto result = runJob(locale, catalogue, formats);
    check(result.status == Status::passed);
    check(mentions(result, "GUI tests are skipped: the editor is not opened"));
    check(!mentions(result, "No editor is opened"));
};

auto tTimeout = test("Validator/theTimeoutRunsFromATestsLastProgress") = []
{
    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureEffect"));

    auto loop = [](bool progresses)
    {
        return [progresses](TestContext& context)
        {
            for (auto step = 0; step < 8; ++step)
            {
                if (context.expired())
                    return;

                std::this_thread::sleep_for(std::chrono::milliseconds(50));

                if (progresses)
                    context.resetTimeout();
            }

            context.expect(true, "the loop ran to its end");
        };
    };

    auto catalogue = Catalogue();
    catalogue.add({.name = "progressing", .level = 1, .run = loop(true)});
    catalogue.add({.name = "stalled", .level = 1, .run = loop(false)});

    auto progressing = jobFor("progressing", plugin);
    progressing.options.timeoutMs = 150;
    check(runJob(progressing, catalogue, formats).status == Status::passed);

    auto stalled = jobFor("stalled", plugin);
    stalled.options.timeoutMs = 150;
    const auto result = runJob(stalled, catalogue, formats);
    check(result.status == Status::failed);
    check(mentions(result, "made no progress for the timeout of 150 ms"));
};

auto tPump = test("Validator/aPumpLastsItsTimeAndRunsWhatWasPosted") = []
{
    for (auto round = 0; round < 20; ++round)
    {
        auto ran = false;
        eacp::Threads::callAsync([&ran] { ran = true; });

        const auto start = std::chrono::steady_clock::now();
        pumpEventLoopFor(10);
        const auto elapsed = std::chrono::steady_clock::now() - start;

        check(ran);
        check(elapsed >= std::chrono::milliseconds(10));
        check(elapsed < std::chrono::milliseconds(500));
    }
};

// Timed rounds (TimedRounds.h, Editor Automation's) last their budget on
// steady_clock, however long each round or pause takes, but run at least their
// minimum, and stop when told.
auto tTimedRounds = test("Validator/timedRoundsLastTheirBudget") = []
{
    using std::chrono::milliseconds;
    const auto never = [] { return false; };

    {
        auto rounds = TimedRounds {
            .budget = milliseconds(60), .pause = milliseconds(10), .minRounds = 1};
        const auto start = std::chrono::steady_clock::now();
        const auto count = runTimedRounds(rounds, never, [] {});
        const auto elapsed = std::chrono::steady_clock::now() - start;

        check(count >= 2);
        check(elapsed >= milliseconds(60));
        check(elapsed < milliseconds(2000));
    }

    // Rounds slower than the budget allows end on time, not on a count.
    {
        auto rounds = TimedRounds {
            .budget = milliseconds(100), .pause = milliseconds(0), .minRounds = 1};
        const auto count = runTimedRounds(
            rounds, never, [] { std::this_thread::sleep_for(milliseconds(30)); });

        check(count >= 1);
        check(count <= 4);
    }

    // The minimum overruns the budget.
    {
        auto rounds = TimedRounds {
            .budget = milliseconds(0), .pause = milliseconds(1), .minRounds = 5};
        check(runTimedRounds(rounds, never, [] {}) == 5);
    }

    // And stop() ends the run before the minimum.
    {
        auto rounds = TimedRounds {.budget = milliseconds(10000),
                                   .pause = milliseconds(1),
                                   .minRounds = 100};
        auto count = 0;
        check(runTimedRounds(
                  rounds, [&] { return count == 3; }, [&] { ++count; })
              == 3);
    }
};

// sleepFor lasts its time on steady_clock, and stop() ends it at once.
auto tSleepFor = test("Validator/sleepForLastsItsTimeUnlessStopped") = []
{
    using std::chrono::milliseconds;

    auto start = std::chrono::steady_clock::now();
    sleepFor(milliseconds(50), [] { return false; });
    auto elapsed = std::chrono::steady_clock::now() - start;

    check(elapsed >= milliseconds(50));
    check(elapsed < milliseconds(2000));

    start = std::chrono::steady_clock::now();
    sleepFor(milliseconds(10000), [] { return true; });
    elapsed = std::chrono::steady_clock::now() - start;

    check(elapsed < milliseconds(1000));
};

} // namespace ValidatorTests
