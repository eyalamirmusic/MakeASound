// Stressor's command line without running anything: options written out by
// argumentsFor parse back to the same options, --tests takes only test names
// (in any case, spelled back as the catalogue spells them) and lists the valid
// ones when given another, and a repro command for one test of one plugin
// carries what repeats it and nothing else.

#include <CommandLine.h>
#include <ToolOptions.h>

#include <MakeASound/Hosting/Workers/WorkerPool.h>

#include <NanoTest/NanoTest.h>

#include <string>
#include <string_view>

namespace StressorCommandLineTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Stressor;

namespace
{
bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

bool contains(const Vector<std::string>& items, std::string_view item)
{
    for (const auto& candidate: items)
        if (candidate == item)
            return true;

    return false;
}

// Every field the command line carries, compared; `command` is not one.
void checkSame(const ToolOptions& a, const ToolOptions& b)
{
    const auto& x = a.validation;
    const auto& y = b.validation;

    check(x.strictness == y.strictness, "strictness");
    check(x.timeoutMs == y.timeoutMs, "timeout");
    check(x.repeats == y.repeats, "repeats");
    check(x.randomise == y.randomise, "randomise");
    check(x.seed == y.seed, "seed");
    check(x.sampleRates == y.sampleRates, "sample rates");
    check(x.blockSizes == y.blockSizes, "block sizes");
    check(x.skipGuiTests == y.skipGuiTests, "skip gui tests");
    check(x.disabledTests == y.disabledTests, "disabled tests");
    check(x.verbose == y.verbose, "verbose");

    check(a.paths == b.paths, "paths");
    check(a.mode == b.mode, "mode");
    check(a.jobs == b.jobs, "jobs");
    check(a.maxPerPlugin == b.maxPerPlugin, "max per plugin");
    check(a.failFast == b.failFast, "fail fast");
    check(a.externals.auval == b.externals.auval, "auval");
    check(a.externals.vst3Validator == b.externals.vst3Validator, "vst3 validator");
    check(a.tests == b.tests, "tests");
    check(a.outputDir == b.outputDir, "output dir");
    check(a.junitXml == b.junitXml, "junit");
    check(a.jsonResults == b.jsonResults, "json");
}

ToolOptions parsed(const Vector<std::string>& arguments)
{
    const auto result = parseToolOptions(arguments);
    check(result.options.has_value(), result.problem);
    return result.options.value_or(ToolOptions());
}
} // namespace

auto tRoundTrip = test("StressorCommandLine/everyOptionRoundTrips") = []
{
    auto options = ToolOptions();
    auto& validation = options.validation;

    validation.strictness = 9;
    validation.timeoutMs = 1234;
    validation.repeats = 3;
    validation.randomise = true;
    validation.seed = 0x7b2f;
    validation.sampleRates = {22050.0, 44100.5};
    validation.blockSizes = {32, 4096};
    validation.skipGuiTests = true;
    validation.disabledTests = {"Fuzz parameters", "Plugin info"};
    validation.verbose = true;

    options.paths = {"/plugins/with space/It's \"quoted\".vst3", "aufx:dely:appl"};
    options.mode = RunMode::perPlugin;
    options.jobs = Hosting::defaultWorkerJobCount() + 3;
    options.maxPerPlugin = 2;
    options.failFast = true;
    options.externals = {.auval = true};
    options.tests = {"auval", "Plugin info"};
    options.outputDir = "/out dir";
    options.junitXml = "/out dir/junit.xml";
    options.jsonResults = "/out dir/report.json";

    checkSame(options, parsed(argumentsFor(options)));

    // None of the externals is --no-external.
    options.externals = {.auval = false, .vst3Validator = false};
    const auto none = argumentsFor(options);
    check(contains(none, "--no-external"));
    checkSame(options, parsed(none));

    // The VST 3 validator, which only runs when asked for, alone or with auval.
    options.externals = {.auval = false, .vst3Validator = true};
    checkSame(options, parsed(argumentsFor(options)));

    options.externals = {.auval = true, .vst3Validator = true};
    options.tests = {"vst3 validator", "Plugin info"};
    checkSame(options, parsed(argumentsFor(options)));

    // --tests naming it without it selected says so with an explicit list.
    options.externals = {.auval = true, .vst3Validator = false};
    const auto withoutIt = argumentsFor(options);
    check(contains(withoutIt, "--external"));
    checkSame(options, parsed(withoutIt));
};

// The sample rates as written: 15 significant digits, trailing zeros dropped.
auto tNumbers = test("StressorCommandLine/sampleRatesKeepTheirText") = []
{
    auto options = ToolOptions();
    options.jobs = Hosting::defaultWorkerJobCount();
    options.paths = {"a.vst3"};
    options.validation.sampleRates = {
        44100.0, 44100.5, 0.1, 1.0 / 3.0, 1e20, 2.5e-7};
    options.validation.blockSizes = {64, 4096};

    const auto expected = std::string(
        "Stressor --sample-rates "
        "44100,44100.5,0.1,0.333333333333333,1e+20,2.5e-07 --block-sizes 64,4096 "
        "a.vst3");
    check(commandLineFor(options) == expected, commandLineFor(options));

    const auto reparsed = commandLineFor(parsed(argumentsFor(options)));
    check(reparsed == expected, reparsed);
};

auto tDefaults = test("StressorCommandLine/theDefaultsWriteOnlyThePlugins") = []
{
    auto options = ToolOptions();
    options.jobs = Hosting::defaultWorkerJobCount();
    options.paths = {"a.vst3"};

    // Stressor's strictness is 10 unless given, not Validator::Options' 5.
    check(options.validation.strictness == 10);
    check(parsed({"a.vst3"}).validation.strictness == 10);

    const auto arguments = argumentsFor(options);
    check(arguments.size() == 1 && arguments[0] == "a.vst3");
    check(commandLineFor(options) == "Stressor a.vst3", commandLineFor(options));
};

auto tTestsFlag = test("StressorCommandLine/testsTakesTestNamesInAnyCase") = []
{
    const auto options =
        parsed({"--tests", "plugin info, Open plugin (cold),AUVAL", "a.vst3"});

    check(options.tests
          == Vector<std::string> {"Plugin info", "Open plugin (cold)", "auval"});
    check(isSelected(options, "Plugin info"));
    check(!isSelected(options, "Fuzz parameters"));
    check(isSelected(ToolOptions(), "Fuzz parameters"),
          "no --tests runs every test");

    const auto valid = validTestNames();
    check(contains(valid, "Audio processing"));
    check(contains(valid, "auval"));
    check(contains(valid, "vst3 validator"));
    check(valid[valid.size() - 2] == "auval" && valid.back() == "vst3 validator",
          "the externals come after the core tests");
    check(!contains(valid, "aaxval"));
};

auto tExternals = test("StressorCommandLine/externalTakesAuvalOrNone") = []
{
    check(parsed({"--external", "AUVAL", "a.vst3"}).externals.auval);
    check(!parsed({"--external", "none", "a.vst3"}).externals.auval);
    check(parsed({"a.vst3"}).externals.auval, "auval runs by default");

    const auto result = parseToolOptions({"--external", "aaxval", "a.vst3"});
    check(!result.options.has_value());
    check(contains(result.problem, "'aaxval'"), result.problem);
    check(contains(result.problem, "auval and/or vst3validator"), result.problem);
};

// Steinberg's validator runs only when asked for: --external names it (as
// "vst3validator" or "vst3 validator"), or --tests does with no --external.
auto tVST3ValidatorOptIn =
    test("StressorCommandLine/theVST3ValidatorRunsOnlyWhenAskedFor") = []
{
    check(!parsed({"a.vst3"}).externals.vst3Validator, "off by default");
    check(!ToolOptions().externals.vst3Validator);

    const auto both = parsed({"--external", "auval,vst3validator", "a.vst3"});
    check(both.externals.auval && both.externals.vst3Validator);

    const auto alone = parsed({"--external", "VST3 Validator", "a.vst3"});
    check(!alone.externals.auval && alone.externals.vst3Validator);

    check(!parsed({"--no-external", "a.vst3"}).externals.vst3Validator);
    check(!parsed({"--external", "auval", "a.vst3"}).externals.vst3Validator);

    const auto named = parsed({"--tests", "vst3 validator", "a.vst3"});
    check(named.externals.vst3Validator && named.externals.auval);

    check(!parsed({"--tests", "vst3 validator", "--external", "auval", "a.vst3"})
               .externals.vst3Validator);
    check(!parsed({"--tests", "vst3 validator", "--no-external", "a.vst3"})
               .externals.vst3Validator);
};

auto tUnknownTest = test("StressorCommandLine/anUnknownTestListsTheValidNames") = []
{
    const auto result =
        parseToolOptions({"--tests", "Plugin info,No such", "a.vst3"});

    check(!result.options.has_value());
    check(contains(result.problem, "'No such'"), result.problem);
    check(contains(result.problem, "Open plugin (cold)"), result.problem);
    check(contains(result.problem, "auval"), result.problem);
};

auto tQuoting = test("StressorCommandLine/plainArgumentsAreNotQuoted") = []
{
    check(quoteArgument("--strictness-level") == "--strictness-level");
    check(quoteArgument("/a/b.vst3") == "/a/b.vst3");
    check(quoteArgument("aufx:dely:appl") == "aufx:dely:appl");
    check(quoteArgument("with space") != "with space");
    check(quoteArgument("").size() == 2, "an empty argument is a pair of quotes");
};

auto tRepro = test("StressorCommandLine/aReproNamesOneTestOfOnePlugin") = []
{
    auto run = ToolOptions();
    run.validation.strictness = 10;
    run.validation.seed = 0x2026;
    run.validation.sampleRates = {44100.0};
    run.validation.blockSizes = {64, 512};
    run.validation.skipGuiTests = true;
    run.paths = {"/plugins", "/more"};
    run.jsonResults = "/out/report.json";
    run.failFast = true;
    run.jobs = 7;

    auto plugin = Hosting::PluginDescription();
    plugin.path = "/plugins/My Effect.vst3";
    plugin.classId = "ABCD";
    plugin.name = "My Effect";

    const auto repro = reproOptionsFor(run, plugin, "Fuzz parameters");
    const auto arguments = argumentsFor(repro);

    // The run mode and the timeout are the defaults, so not written.
    check(!contains(arguments, "--run-mode"));
    check(!contains(arguments, "--timeout-ms"));
    check(!contains(arguments, "--json-results"));
    check(!contains(arguments, "--fail-fast"));
    check(!contains(arguments, "--jobs"));

    const auto back = parsed(arguments);
    check(back.paths == Vector<std::string> {plugin.path});
    check(back.tests == Vector<std::string> {"Fuzz parameters"});
    check(back.validation.strictness == 10);
    check(back.validation.seed == 0x2026);
    check(back.validation.sampleRates == run.validation.sampleRates);
    check(back.validation.blockSizes == run.validation.blockSizes);
    check(back.mode == RunMode::perTest);

    // And when they are not the defaults, they are.
    run.mode = RunMode::perPlugin;
    run.validation.timeoutMs = 60000;

    const auto other =
        parsed(argumentsFor(reproOptionsFor(run, plugin, "Plugin info")));
    check(other.mode == RunMode::perPlugin);
    check(other.validation.timeoutMs == 60000);

    const auto text = reproCommandFor(run, plugin, "Plugin info");
    check(text.starts_with("Stressor "), text);
    check(contains(text, "--tests"), text);
    check(contains(text, "0x2026"), text);
};

// Steinberg's validator is off by default, so its repro asks for it, in the
// options (which the GUI's rerun runs as they are) and on the line.
auto tReproVST3Validator =
    test("StressorCommandLine/aReproOfTheVST3ValidatorAsksForIt") = []
{
    auto run = ToolOptions();
    run.validation.seed = 0x2026;
    run.externals.vst3Validator = true;

    auto plugin = Hosting::PluginDescription();
    plugin.path = "/plugins/Effect.vst3";

    const auto repro = reproOptionsFor(run, plugin, "vst3 validator");
    check(repro.externals.vst3Validator);
    check(repro.tests == Vector<std::string> {"vst3 validator"});

    const auto back = parsed(argumentsFor(repro));
    check(back.externals.vst3Validator);
    check(back.tests == Vector<std::string> {"vst3 validator"});

    // Any other test leaves it off.
    check(!reproOptionsFor(run, plugin, "Plugin info").externals.vst3Validator);
};

} // namespace StressorCommandLineTests
