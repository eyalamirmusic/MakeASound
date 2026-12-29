// Tools/Stressor run as a program over the fixtures: the clean ones pass in
// every run mode with the allocation check live, the broken ones fail the test
// that catches them, a worker that crashes or hangs costs only the test it was
// in, the reports parse, --jobs holds, the exit codes say what happened, and the
// worker protocol answers on its own.

#include "StressorToolHelpers.h"

#include <MakeASound/Validator/MakeASoundValidator.h>

#include <Miro/Reflection/Serialize.h>

#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/Strings.h>

#include <NanoTest/NanoTest.h>

#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_BROKEN_DIR
#error "MAKEASOUND_HOST_FIXTURE_BROKEN_DIR must name the broken fixtures' folder"
#endif

#ifndef MAKEASOUND_STRESSOR_RELEASE_MANIFEST
#error "MAKEASOUND_STRESSOR_RELEASE_MANIFEST must name StressorRelease.json"
#endif

namespace StressorToolTests
{
using namespace nano;
using namespace MakeASound;
using namespace StressorToolHelpers;

namespace
{
std::string effect()
{
    return bundleIn(MAKEASOUND_HOST_FIXTURE_VST3_DIR, "HostFixtureEffect");
}

std::string broken(const char* name)
{
    return bundleIn(MAKEASOUND_HOST_FIXTURE_BROKEN_DIR, name);
}

std::string instrument()
{
    return bundleIn(MAKEASOUND_HOST_FIXTURE_VST3_DIR, "HostFixtureInstrument");
}

// A quick, complete run: every core test but the editor tests (strictness 10;
// at 10 "Editor Automation" alone takes 10 s, and the editor tests have their
// own case) over one rate and two block sizes, with a fixed seed and no
// external validator.
Vector<std::string> quickArguments(const std::string& mode, const FilePath& json)
{
    return {"validate",
            "--skip-gui-tests",
            "--strictness-level",
            "10",
            "--sample-rates",
            "44100",
            "--block-sizes",
            "64,512",
            "--random-seed",
            "0x2026",
            "--timeout-ms",
            "60000",
            "--no-external",
            "--run-mode",
            mode,
            "--json-results",
            json.str()};
}

ToolRun quickRun(const std::string& mode,
                 const FilePath& json,
                 const std::string& plugin,
                 const Vector<std::string>& more = {})
{
    auto arguments = quickArguments(mode, json);

    for (const auto& argument: more)
        arguments.add(argument);

    arguments.add(plugin);
    return runTool(arguments);
}

// The clean effect through `mode`: every test passes, "Allocations during
// process" included wherever this platform can watch the heap (where the test
// binary itself can), which is what proves the tool exports its operator new.
void checkCleanRun(const std::string& mode)
{
    const auto folder = caseFolder("clean-" + mode);
    const auto json = folder / "report.json";
    const auto run = quickRun(mode, json, effect());

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(!contains(run.output(), "MAKEASOUND_VALIDATE:"),
          "the parent's stdout carries no protocol lines");

    const auto report = readJson(json);
    check(report.isObject());

    if (!report.isObject())
        return;

    check(report["summary"]["failed"].asInteger() == 0);
    check(report["summary"]["errors"].asInteger() == 0);
    check(report["summary"]["tests"].asInteger() >= 8);
    check(statusOf(report, "Audio processing") == "passed");
    check(report["warnings"].isArray() && report["warnings"].asArray().empty());
    check(!contains(run.output(), "WARN "), run.output());

    const auto allocations = statusOf(report, "Allocations during process");

    if (Validator::allocationChecking().available)
        check(allocations == "passed",
              messagesOf(report, "Allocations during process"));
    else
        check(allocations == "skipped");
}
} // namespace

auto tHelp = test("StressorTool/helpListsTheOptionsAndModes") = []
{
    const auto run = runTool({"--help"});

    check(run.exitCode() == 0);
    check(contains(run.output(), "--run-mode"));
    check(contains(run.output(), "--strictness-level"));
    check(contains(run.output(), "--makeasound-validate"));
    check(!contains(run.output(), "aaxval"), run.output());
};

auto tBadArguments = test("StressorTool/badArgumentsExitWithTwo") = []
{
    // No arguments is the window where one can show; headless, the command
    // line's "nothing to validate".
    const auto empty = runTool({}, headlessEnvironment());
    check(empty.exitCode() == 2);
    check(contains(empty.process.errorOutput, "nothing to validate"));
    check(runTool({"--bogus", effect()}).exitCode() == 2);
    check(runTool({"--run-mode", "sideways", effect()}).exitCode() == 2);
    check(runTool({"--random-seed", "0xZZ", effect()}).exitCode() == 2);
    check(runTool({"--strictness-level", "11", effect()}).exitCode() == 2);
    check(runTool({"--external", "bogus", effect()}).exitCode() == 2);
    check(runTool({"--external", "auval,bogus", effect()}).exitCode() == 2);
    check(runTool({"--external", "aaxval", effect()}).exitCode() == 2);
    check(runTool({"--aax-tools", "/tools", effect()}).exitCode() == 2);
    check(runTool({"--makeasound-validate", "not a request"}).exitCode() == 2);
};

auto tListTests = test("StressorTool/listTestsShowsTheCatalogue") = []
{
    const auto run = runTool({"list-tests", "--strictness-level", "5"});

    check(run.exitCode() == 0);
    check(contains(run.output(), "Audio processing"));
    check(contains(run.output(), "Plugin programs"));
    check(contains(run.output(), "Allocations during process"));
    check(contains(run.output(), "Automation"));
    check(contains(run.output(), "\nParameters "));
    check(contains(run.output(), "Parameter thread safety"));
    check(contains(run.output(), "Non-releasing audio processing"));
    check(contains(run.output(),
                   "Ensuring that the locale does not change during execution"));
    check(contains(run.output(),
                   "Process called with a larger than prepared block size"));
    check(contains(run.output(), "Basic bus"));
    check(contains(run.output(), "Bus layout processing"));
    check(contains(run.output(), "\nEditor "));
    check(contains(run.output(), "Open editor whilst processing"));
    check(contains(run.output(), "Editor Automation"));
    check(contains(run.output(), "Editor stress"));
    check(contains(run.output(), "Background thread state"));
    check(contains(run.output(), ", GUI"));
    check(contains(run.output(), "not at this strictness"));
    check(contains(run.output(), "auval"));
    check(contains(run.output(), "vst3 validator  external, with --external "
                                 "vst3validator: every VST3"));
    check(!contains(run.output(), "aaxval"));

    // Strictness 10 by default, where every test runs.
    const auto byDefault = runTool({"list-tests"});
    check(byDefault.exitCode() == 0);
    check(contains(byDefault.output(), "Editor stress"));
    check(contains(byDefault.output(), "extensive tests (-e)"));
    check(!contains(byDefault.output(), "not at this strictness"),
          byDefault.output());
};

// Whether this build has Steinberg's validator beside the tool
// (MAKEASOUND_BUILD_VST3_VALIDATOR), as list-tests says.
bool hasVST3Validator()
{
    const auto run = runTool({"list-tests"});
    return run.exitCode() == 0 && !contains(run.output(), "not in this build");
}

// Steinberg's validator over the clean effect when asked for, as pluginval runs
// it at strictness 5 (no -e), beside the core tests: the run's only external.
// In a build without it, the test is reported skipped, saying why.
auto tVST3Validator =
    test("StressorTool/theVST3ValidatorPassesTheCleanEffectWhenAsked") = []
{
    const auto json = caseFolder("vst3-validator") / "report.json";
    const auto run = runTool({"--strictness-level",
                              "5",
                              "--skip-gui-tests",
                              "--sample-rates",
                              "44100",
                              "--block-sizes",
                              "64",
                              "--external",
                              "vst3validator",
                              "--json-results",
                              json.str(),
                              effect()});
    const auto report = readJson(json);

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(statusOf(report, "Plugin info") == "passed");

    // Its stdout is a pipe: each job that starts is a RUN line, the external
    // validator's too, before its result.
    const auto& output = run.output();
    const auto started = output.find("RUN   HostFixtureEffect (VST3)");
    check(started != std::string::npos, output);
    check(started < output.find("PASS  "), output);

    const auto hasRunLine = [&](std::string_view test)
    {
        for (const auto& line: eacp::Strings::split(output, '\n'))
        {
            const auto text = eacp::Strings::trim(line);

            if (text.starts_with("RUN ") && text.ends_with(test))
                return true;
        }

        return false;
    };

    check(hasRunLine("Plugin info"), output);

    if (hasVST3Validator())
    {
        check(hasRunLine("vst3 validator"), output);
        check(statusOf(report, "vst3 validator") == "passed",
              messagesOf(report, "vst3 validator"));
        check(contains(messagesOf(report, "vst3 validator"), "exited with code: 0"));
    }
    else
    {
        check(statusOf(report, "vst3 validator") == "skipped");
        check(contains(messagesOf(report, "vst3 validator"),
                       "MAKEASOUND_BUILD_VST3_VALIDATOR"),
              messagesOf(report, "vst3 validator"));
    }
};

// Left out when --external leaves it out (its default, which
// StressorCommandLine checks, is off), with --no-external, below its level (5,
// as pluginval's), and when --disabled-tests names it. --tests names it in each
// run, which alone would ask for it.
auto tVST3ValidatorExcluded =
    test("StressorTool/theVST3ValidatorIsLeftOutUnlessAsked") = []
{
    auto runWith = [](const std::string& name, const Vector<std::string>& more)
    {
        const auto json = caseFolder(name) / "report.json";
        auto arguments = Vector<std::string> {"--skip-gui-tests",
                                              "--sample-rates",
                                              "44100",
                                              "--block-sizes",
                                              "64",
                                              "--tests",
                                              "Plugin info,vst3 validator",
                                              "--json-results",
                                              json.str()};

        for (const auto& argument: more)
            arguments.add(argument);

        arguments.add(effect());
        const auto run = runTool(arguments);

        check(run.exitCode() == 0);
        return readJson(json);
    };

    const auto auvalOnly = runWith("vst3-validator-auval", {"--external", "auval"});
    check(testIn(auvalOnly, "vst3 validator") == nullptr);
    check(statusOf(auvalOnly, "Plugin info") == "passed");

    const auto noExternal = runWith("vst3-validator-off", {"--no-external"});
    check(testIn(noExternal, "vst3 validator") == nullptr);

    const auto belowLevel = runWith(
        "vst3-validator-level",
        {"--strictness-level", "4", "--external", "auval,vst3validator"});
    check(testIn(belowLevel, "vst3 validator") == nullptr);

    const auto disabled = runWith("vst3-validator-disabled",
                                  {"--external",
                                   "vst3validator",
                                   "--disabled-tests",
                                   "vst3 validator"});
    check(testIn(disabled, "vst3 validator") == nullptr);
};

// The editor tests through the tool, over the instrument at strictness 5 in each
// worker mode: with GUI tests on, "Editor", "Open editor whilst processing" and
// "Editor Automation" run and pass, whether or not the workers can show a window
// (where they cannot, each says why it opened nothing, and so does the run);
// --skip-gui-tests leaves them out and the locale test still runs.
auto tEditorTests =
    test("StressorTool/theEditorTestsRunUnlessGuiTestsAreSkipped") = []
{
    const auto folder = caseFolder("editor-tests");
    const auto editorTests = {"Editor",
                              "Open editor whilst processing",
                              "Editor Automation"};
    const auto locale =
        std::string("Ensuring that the locale does not change during execution");

    auto runWith = [&](const std::string& name, const Vector<std::string>& more)
    {
        const auto json = folder / (name + ".json");
        auto arguments = Vector<std::string> {"--strictness-level",
                                              "5",
                                              "--sample-rates",
                                              "44100",
                                              "--block-sizes",
                                              "64",
                                              "--random-seed",
                                              "0x2026",
                                              "--no-external",
                                              "--json-results",
                                              json.str()};

        for (const auto& argument: more)
            arguments.add(argument);

        arguments.add(instrument());
        const auto run = runTool(arguments);

        if (run.exitCode() != 0)
            printRun(run);

        check(run.exitCode() == 0);
        return readJson(json);
    };

    for (const auto* mode: {"per-test", "per-plugin", "in-process"})
    {
        const auto report = runWith(mode, {"--run-mode", mode});

        for (const auto* name: editorTests)
            check(statusOf(report, name) == "passed", messagesOf(report, name));

        check(statusOf(report, locale) == "passed");
    }

    const auto skipped = runWith("skipped", {"--skip-gui-tests"});

    for (const auto* name: editorTests)
        check(testIn(skipped, name) == nullptr);

    check(statusOf(skipped, locale) == "passed");
    check(!contains(messagesOf(skipped, locale), "No editor is opened"));
};

auto tCleanPerTest = test("StressorTool/aCleanPluginPassesPerTest") = []
{ checkCleanRun("per-test"); };

auto tCleanPerPlugin = test("StressorTool/aCleanPluginPassesPerPlugin") = []
{ checkCleanRun("per-plugin"); };

auto tCleanInProcess = test("StressorTool/aCleanPluginPassesInProcess") = []
{ checkCleanRun("in-process"); };

auto tNaN = test("StressorTool/theNaNFixtureFailsAudioProcessing") = []
{
    const auto json = caseFolder("nan") / "report.json";
    const auto run = quickRun("per-test", json, broken("HostFixtureBrokenNaN"));

    check(run.exitCode() == 1);
    check(statusOf(readJson(json), "Audio processing") == "failed");
    check(contains(run.output(), "to repeat this run"));
};

auto tBrokenState = test("StressorTool/theBrokenStateFixtureFailsRestoration") = []
{
    const auto json = caseFolder("broken-state") / "report.json";
    const auto run = quickRun("per-test", json, broken("HostFixtureBrokenState"));
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Plugin state restoration") == "failed");
    check(statusOf(report, "Plugin state") == "passed");
};

auto tDependentState =
    test("StressorTool/theDependentStateFixturePassesEveryTest") = []
{
    const auto json = caseFolder("dependent-state") / "report.json";
    const auto run = quickRun("per-test", json, broken("HostFixtureDependentState"));

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(statusOf(readJson(json), "Plugin state restoration") == "passed");
    check(statusOf(readJson(json), "Discrete parameter state restoration")
          == "passed");
};

// In per-plugin mode too, where the tests share a worker: only the discrete
// test fails, naming the switch.
auto tBrokenDiscrete =
    test("StressorTool/theBrokenDiscreteFixtureFailsDiscreteRestoration") = []
{
    const auto json = caseFolder("broken-discrete") / "report.json";
    const auto run =
        quickRun("per-plugin", json, broken("HostFixtureBrokenDiscrete"));
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Discrete parameter state restoration") == "failed");
    check(contains(messagesOf(report, "Discrete parameter state restoration"),
                   "Raw Switch"));
    check(statusOf(report, "Plugin state restoration") == "passed");
    check(statusOf(report, "Plugin state") == "passed");
    check(report["summary"]["failed"].asInteger() == 1);
};

// Per plugin, so the parameter tests share a worker with the rest: only
// "Automation" fails, and the clean effect's run (checkCleanRun) passes it.
auto tBrokenAutomation =
    test("StressorTool/theBrokenAutomationFixtureFailsAutomation") = []
{
    const auto json = caseFolder("broken-automation") / "report.json";
    const auto run =
        quickRun("per-plugin", json, broken("HostFixtureBrokenAutomation"));
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Automation") == "failed");
    check(contains(messagesOf(report, "Automation"), "under automation"));
    check(statusOf(report, "Audio processing") == "passed");
    check(statusOf(report, "Parameters") == "passed");
    check(statusOf(report, "Parameter thread safety") == "passed");
    check(report["summary"]["failed"].asInteger() == 1);
};

// Each test in a worker of its own, which starts in the C locale: the locale
// test's load changes it, and that test alone fails.
auto tBrokenLocale =
    test("StressorTool/theBrokenLocaleFixtureFailsTheLocaleTest") = []
{
    const auto json = caseFolder("broken-locale") / "report.json";
    const auto run = quickRun("per-test", json, broken("HostFixtureBrokenLocale"));
    const auto report = readJson(json);
    const auto name = "Ensuring that the locale does not change during execution";

    check(run.exitCode() == 1);
    check(statusOf(report, name) == "failed");
    check(contains(messagesOf(report, name), "Plugin changed locale"));
    check(statusOf(report, "Non-releasing audio processing") == "passed");
    check(report["summary"]["failed"].asInteger() == 1);
};

// The locale fixture beside a clean one, all in the tool's own process, where
// discovery loads both too: the fixture's change is set back after each scan
// and job, so only its locale test fails, the clean effect passes everything,
// in either order, and the tool's own summary still prints "3.5 s", not "3,5 s".
auto tBrokenLocaleMixed =
    test("StressorTool/aLocaleChangeDoesNotLeakIntoAnotherPluginInProcess") = []
{
    const auto name = "Ensuring that the locale does not change during execution";

    for (auto brokenFirst: {true, false})
    {
        const auto json = caseFolder(brokenFirst ? "locale-mixed-broken-first"
                                                 : "locale-mixed-clean-first")
                          / "report.json";
        auto arguments = quickArguments("in-process", json);
        arguments.add("--jobs");
        arguments.add("1");
        const auto first =
            brokenFirst ? broken("HostFixtureBrokenLocale") : effect();
        const auto second =
            brokenFirst ? effect() : broken("HostFixtureBrokenLocale");
        arguments.add(first);
        arguments.add(second);

        const auto run = runTool(arguments);
        const auto reports = readJson(json);

        check(run.exitCode() == 1);
        check(reports.isArray());

        if (!reports.isArray())
        {
            printRun(run);
            continue;
        }

        check(reports.asArray().size() == 2);
        auto sawBroken = false;
        auto sawClean = false;

        for (const auto& report: reports.asArray())
        {
            const auto target = report["target"].asString();

            if (contains(target, "HostFixtureBrokenLocale"))
            {
                sawBroken = true;
                check(statusOf(report, name) == "failed");
                check(report["summary"]["failed"].asInteger() == 1);
                check(report["summary"]["errors"].asInteger() == 0);
            }
            else
            {
                sawClean = true;
                check(statusOf(report, name) == "passed", messagesOf(report, name));
                check(!contains(messagesOf(report, name), "already changed"));
                check(report["summary"]["failed"].asInteger() == 0);
                check(report["summary"]["errors"].asInteger() == 0);
            }
        }

        check(sawBroken && sawClean);

        // The summary's seconds, "in 0.4 s": a point, under the startup locale.
        const auto& output = run.output();
        const auto at = output.rfind("skipped, in ");
        check(at != std::string::npos, output);

        if (at != std::string::npos)
        {
            auto digit = at + std::string_view("skipped, in ").size();

            while (digit < output.size() && output[digit] >= '0'
                   && output[digit] <= '9')
                ++digit;

            check(digit < output.size() && output[digit] == '.', output);
        }
    }
};

auto tAllocates = test("StressorTool/theAllocatingFixtureFailsThroughTheTool") = []
{
    const auto json = caseFolder("allocates") / "report.json";
    const auto run =
        quickRun("per-test", json, broken("HostFixtureBrokenAllocates"));
    const auto status = statusOf(readJson(json), "Allocations during process");

    if (Validator::allocationChecking().available)
    {
        check(run.exitCode() == 1);
        check(status == "failed", run.output());
    }
    else
    {
        check(status == "skipped");
    }
};

auto tCrashPerTest = test("StressorTool/aCrashCostsOnlyItsTestPerTest") = []
{
    const auto json = caseFolder("crash-per-test") / "report.json";
    const auto run = quickRun("per-test", json, broken("HostFixtureBrokenCrash"));
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Audio processing") == "error");
    check(contains(messagesOf(report, "Audio processing"), "crashed"),
          messagesOf(report, "Audio processing"));

    // The tests that never process still ran, and passed.
    check(statusOf(report, "Open plugin (cold)") == "passed");
    check(statusOf(report, "Plugin info") == "passed");
    check(statusOf(report, "Automatable Parameters") == "passed");
    check(testIn(report, "Plugin state restoration") != nullptr);
};

auto tCrashPerPlugin = test("StressorTool/aCrashRequeuesTheRestPerPlugin") = []
{
    const auto json = caseFolder("crash-per-plugin") / "report.json";
    const auto run = quickRun("per-plugin", json, broken("HostFixtureBrokenCrash"));
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Audio processing") == "error");
    check(contains(messagesOf(report, "Audio processing"), "crashed"));

    // Every test after the crash was reported, from new workers.
    check(statusOf(report, "Plugin info") == "passed");
    check(testIn(report, "Fuzz parameters") != nullptr);
    check(testIn(report, "Plugin state restoration") != nullptr);
    check(testIn(report, "Allocations during process") != nullptr);
    check(numberBefore(run.output(), " worker process") > 1, run.output());
};

// A plugin that passes everything and then crashes the process at exit: every
// test passes and the run exits 0, but the crash is a warning on the plugin, on
// the console, in the JSON's "warnings" and in the JUnit suite's system-err.
// Per plugin, one worker prepares it, so exactly one warning.
auto tExitCrashPerPlugin = test("StressorTool/aCrashAtExitIsAWarningPerPlugin") = []
{
    const auto folder = caseFolder("exit-crash-per-plugin");
    const auto json = folder / "report.json";
    const auto junit = folder / "report.xml";
    const auto run = quickRun("per-plugin",
                              json,
                              broken("HostFixtureBrokenExitCrash"),
                              {"--junit-xml", junit.str()});
    const auto report = readJson(json);

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(report["summary"]["failed"].asInteger() == 0);
    check(report["summary"]["errors"].asInteger() == 0);
    check(statusOf(report, "Audio processing") == "passed");
    check(report["warnings"].isArray());

    if (!report["warnings"].isArray())
        return;

    const auto& warnings = report["warnings"].asArray();
    check(warnings.size() == 1, run.output());

    if (warnings.size() == 1)
        check(contains(warnings[0].asString(), "crashed"), warnings[0].asString());

    check(contains(run.output(), "WARN  HostFixtureBrokenExitCrash"), run.output());
    check(contains(run.output(), "1 warning(s)"), run.output());

    const auto xml = eacp::Files::readFile(junit);
    check(contains(xml, "<system-err>the worker crashed"), xml);
    check(!contains(xml, "<failure") && !contains(xml, "<error"), xml);
};

// Per test, each worker that prepared it warns; the ones that never did, and
// every test, are clean.
auto tExitCrashPerTest = test("StressorTool/aCrashAtExitIsAWarningPerTest") = []
{
    const auto json = caseFolder("exit-crash-per-test") / "report.json";
    const auto run =
        quickRun("per-test", json, broken("HostFixtureBrokenExitCrash"));
    const auto report = readJson(json);

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(report["summary"]["failed"].asInteger() == 0);
    check(report["summary"]["errors"].asInteger() == 0);
    check(report["warnings"].isArray());

    if (!report["warnings"].isArray())
        return;

    const auto& warnings = report["warnings"].asArray();
    const auto tests = static_cast<int>(report["tests"].asArray().size());
    check(!warnings.empty(), run.output());
    check(static_cast<int>(warnings.size()) < tests, run.output());

    for (const auto& warning: warnings)
        check(contains(warning.asString(), "after its last test"),
              warning.asString());
};

auto tHang = test("StressorTool/aHangIsKilledAtItsTimeout") = []
{
    const auto json = caseFolder("hang") / "report.json";
    const auto run = runTool({"--strictness-level",
                              "3",
                              "--sample-rates",
                              "44100",
                              "--block-sizes",
                              "64",
                              "--timeout-ms",
                              "1500",
                              "--no-external",
                              "--disabled-tests",
                              "Open plugin (cold),Open plugin (warm),Plugin info,"
                              "Plugin state,Automatable Parameters,Automation,"
                              "Ensuring that the locale does not change during "
                              "execution",
                              "--json-results",
                              json.str(),
                              broken("HostFixtureBrokenHang")});
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Audio processing") == "error");
    check(contains(messagesOf(report, "Audio processing"), "timed out"));

    // The test's 1.5 s, the 3 s grace, a scan and a launch: well under 20 s.
    check(run.elapsedMs < 20000);
};

auto tReports = test("StressorTool/theReportsAreWrittenAndParse") = []
{
    const auto folder = caseFolder("reports");
    const auto json = folder / "report.json";
    const auto junit = folder / "report.xml";
    const auto logs = folder / "logs";

    const auto run =
        quickRun("per-test",
                 json,
                 effect(),
                 {"--junit-xml", junit.str(), "--output-dir", logs.str()});
    check(run.exitCode() == 0);

    const auto report = readJson(json);
    check(report.isObject());
    check(report["stressor_version"].asString().starts_with("Stressor"));
    check(report["properties"]["seed"].asInteger() == 0x2026);
    check(report["properties"]["strictness_level"].asInteger() == 10);

    const auto xml = eacp::Files::readFile(junit);
    check(xml.starts_with("<?xml"));
    check(contains(xml, "<testsuites"));
    check(contains(xml, "classname=\"stressor.validate\""));

    auto testcases = 0;

    for (auto at = xml.find("<testcase"); at != std::string::npos;
         at = xml.find("<testcase", at + 1))
        ++testcases;

    check(testcases == static_cast<int>(report["tests"].asArray().size()));

    auto texts = 0;
    auto jsons = 0;

    auto everyEntry = eacp::Files::DirectoryOptions();
    everyEntry.includeHidden = true;

    for (const auto& entry: eacp::Files::listDirectory(logs, everyEntry))
    {
        texts += entry.path.extension() == ".txt" ? 1 : 0;
        jsons += entry.path.extension() == ".json" ? 1 : 0;
    }

    check(texts == 1);
    check(jsons == 1);
};

auto tJobs = test("StressorTool/theJobLimitHolds") = []
{
    const auto folder = caseFolder("jobs");

    const auto one =
        quickRun("per-test", folder / "one.json", effect(), {"--jobs", "1"});
    check(one.exitCode() == 0);
    check(numberBefore(one.output(), " at once") == 1, one.output());

    const auto three =
        quickRun("per-test", folder / "three.json", effect(), {"--jobs", "3"});
    check(three.exitCode() == 0);

    const auto most = numberBefore(three.output(), " at once");
    check(most >= 1 && most <= 3, three.output());
};

auto tFailFast = test("StressorTool/failFastSkipsTheRest") = []
{
    const auto json = caseFolder("fail-fast") / "report.json";
    const auto run = quickRun(
        "per-plugin", json, broken("HostFixtureBrokenNaN"), {"--fail-fast"});
    const auto report = readJson(json);

    check(run.exitCode() == 1);
    check(statusOf(report, "Audio processing") == "failed");
    check(statusOf(report, "Fuzz parameters") == "skipped");
    check(contains(messagesOf(report, "Fuzz parameters"), "fail-fast"));
};

auto tWorkerProtocol = test("StressorTool/aWorkerStreamsOneLinePerEvent") = []
{
    // The request a parent would build: one job, base64 of its JSON.
    auto formats = Hosting::FormatManager();
    formats.addDefaultFormats();

    const auto scan = formats.scanTarget(effect()).scan;
    check(scan.classes.size() == 1);

    if (scan.classes.empty())
        return;

    auto job = Validator::Job();
    job.test = "Plugin info";
    job.plugin = scan.classes[0];
    job.seed = 7;

    const auto request = "{\"jobs\":[" + Miro::toJSONString(job) + "]}";
    const auto run =
        runTool({"--makeasound-validate", eacp::Base64::encode(request)});

    check(run.exitCode() == 0);

    auto started = 0;
    auto finished = 0;
    auto passed = false;

    const auto& output = run.output();
    const auto prefix = std::string("MAKEASOUND_VALIDATE:");

    for (auto at = output.find(prefix); at != std::string::npos;
         at = output.find(prefix, at + 1))
    {
        const auto start = at + prefix.size();
        const auto line = output.substr(start, output.find('\n', at) - start);
        const auto event =
            Miro::createFromJSON<Validator::Event>(Miro::Json::parse(line));

        started += event.kind == Validator::EventKind::started ? 1 : 0;

        if (event.kind == Validator::EventKind::finished)
        {
            ++finished;
            passed = event.status == Validator::Status::passed;
        }
    }

    check(started == 1);
    check(finished == 1);
    check(passed, run.output());
};

// The release manifest deploy tools read from the build tree: its keys are a
// contract, and its version is the project's.
auto tReleaseManifest =
    test("StressorTool/theReleaseManifestHoldsTheProjectsVersion") = []
{
    const auto manifest = readJson(MAKEASOUND_STRESSOR_RELEASE_MANIFEST);

    check(manifest["name"].asString() == "Stressor");
    check(manifest["identifier"].asString() == "com.makeasound.stressor");
    check(manifest["version"].asString() == MAKEASOUND_PROJECT_VERSION);
    check(!manifest["company"].asString().empty());
};

} // namespace StressorToolTests
