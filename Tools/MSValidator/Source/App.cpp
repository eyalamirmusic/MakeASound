#include "App.h"
#include "Discovery.h"
#include "External.h"
#include "Scheduler.h"
#include "ToolOptions.h"
#include "WorkerProtocol.h"

#include <MakeASound/Hosting/Scan/ExecutablePath.h>
#include <MakeASound/Validator/MakeASoundValidator.h>

#include <ScanProtocol/ScanWorker.h>

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <ResEmbed/ResEmbed.h>

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <filesystem>
#include <map>
#include <utility>

namespace MakeASound::MSValidator
{

namespace
{
namespace fs = std::filesystem;
namespace Console = eacp::Console;
namespace Strings = eacp::Strings;

using Validator::Status;
using Validator::TestResult;

// Exit codes besides Args::badArguments (2).
constexpr auto exitAllPassed = 0;
constexpr auto exitSomethingFailed = 1;

std::int64_t nowMs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

// The --help text, from Resources/ (embedded by res_embed_add). A file's final
// newline is trimmed, since the parser would print it as one more blank line.
std::string helpText(const std::string& name)
{
    return Strings::trim(ResEmbed::get(name, "MSValidatorHelp").toStringView());
}

std::string seedText(std::int64_t seed)
{
    return Strings::format("0x{:x}", static_cast<std::uint64_t>(seed));
}

std::string_view formatName(PluginFormat format)
{
    switch (format)
    {
        case PluginFormat::VST3:
            return "VST3";
        case PluginFormat::AU:
            return "AU";
        case PluginFormat::AUv3:
            return "AUv3";
        case PluginFormat::AAX:
            return "AAX";
        case PluginFormat::CLAP:
            return "CLAP";
        case PluginFormat::Standalone:
        case PluginFormat::Unknown:
            break;
    }

    return "?";
}

std::string pluginLabel(const Hosting::PluginDescription& plugin)
{
    const auto& name = plugin.name.empty() ? plugin.path : plugin.name;
    return name + " (" + std::string(formatName(plugin.format)) + ")";
}

std::string_view statusWord(Status status)
{
    switch (status)
    {
        case Status::passed:
            return "PASS";
        case Status::failed:
            return "FAIL";
        case Status::error:
            return "ERROR";
        case Status::skipped:
            return "SKIP";
    }

    return "ERROR";
}

// The command line as given, without the program, for the reports' "command".
Vector<std::string> storedArguments()
{
    const auto& stored = eacp::Apps::getAppEnvironment().commandLineArgs;
    auto arguments = Vector<std::string>();

    for (auto i = 1; i < static_cast<int>(stored.size()); ++i)
        arguments.add(stored[i]);

    return arguments;
}

// What the validate command line binds to before it is checked and converted.
struct CommandLine
{
    ToolOptions tool;
    std::string seed;
    std::string sampleRates;
    std::string blockSizes;
    std::string disabledTests;
    std::string runMode = "per-test";
    std::string externals;
    bool noExternal = false;
    Vector<std::string> validatePaths;
};

void declareOptions(eacp::Args::Parser& cli, CommandLine& line)
{
    auto& tool = line.tool;
    auto& options = tool.validation;

    cli.option("--strictness-level", options.strictness, "1 to 10: which tests run")
        .atLeast(1)
        .atMost(10);
    cli.option("--timeout-ms", options.timeoutMs, "how long one test may take")
        .atLeast(1)
        .hint("<ms>");
    cli.option("--repeat", options.repeats, "how many times each test runs")
        .atLeast(1);
    cli.flag("--randomise", options.randomise, "shuffle the jobs by the seed");
    cli.option("--random-seed", line.seed, "the run's seed, hex (0x...) or decimal")
        .hint("<seed>")
        .defaultText("a fresh one, printed");
    cli.option("--sample-rates", line.sampleRates, "comma-separated sample rates")
        .hint("<list>")
        .defaultText("44100,48000,96000");
    cli.option("--block-sizes", line.blockSizes, "comma-separated block sizes")
        .hint("<list>")
        .defaultText("64,128,256,512,1024");
    cli.flag("--skip-gui-tests", options.skipGuiTests, "leave out the editor tests");
    cli.option("--disabled-tests",
               line.disabledTests,
               "a file of test names, one per line, or a comma-separated list")
        .hint("<file|list>");
    cli.flag("--verbose", options.verbose, "stream every test's log");
    cli.option("--output-dir", tool.outputDir, "each plugin's log and JSON go here")
        .hint("<dir>");
    cli.option("--junit-xml", tool.junitXml, "write a JUnit report of the run")
        .hint("<file>");
    cli.option("--json-results",
               tool.jsonResults,
               "write pluginval's JSON report (an array for several plugins)")
        .hint("<file>");
    cli.option("--validate", line.validatePaths, "pluginval's way to name one")
        .hint("<plugin>");
    cli.option("--jobs", tool.jobs, "worker processes at once").atLeast(1);
    cli.option("--run-mode", line.runMode, "a worker per test, per plugin, or none")
        .choices({"per-test", "per-plugin", "in-process"});
    cli.option("--max-per-plugin",
               tool.maxPerPlugin,
               "workers of one plugin at once, 0 for no limit")
        .atLeast(0);
    cli.flag("--fail-fast", tool.failFast, "skip the rest after a failure");
    cli.flag("--no-external",
             line.noExternal,
             "run no external validator (auval, aaxval, vst3 validator)");
    cli.option("--external", line.externals, "the external validators to run")
        .hint("<auval,aaxval,vst3validator>")
        .defaultText("auval,aaxval,vst3validator");
    cli.option("--aax-tools",
               tool.aaxTools,
               "your unpacked AAX Validator folder, holding CommandLineTools/dsh")
        .hint("<dir>")
        .fromEnv("MAKEASOUND_AAX_TOOLS");
    cli.positional(tool.paths,
                   "plugin",
                   "a bundle, a folder of them, or an AU type:subtype:manufacturer");
    cli.epilogue(helpText("Epilogue.txt"));
}

// Converts the text options; an error message, or empty.
std::string finish(CommandLine& line)
{
    auto& tool = line.tool;
    auto& options = tool.validation;

    for (const auto& path: line.validatePaths)
        tool.paths.add(path);

    if (!line.seed.empty())
    {
        const auto seed = parseSeed(line.seed);

        if (!seed.has_value())
            return "--random-seed must be hex (0x...) or decimal, not '" + line.seed
                   + "'";

        options.seed = *seed;
    }

    if (!line.sampleRates.empty())
    {
        const auto rates = parseNumberList(line.sampleRates);

        if (!rates.has_value())
            return "--sample-rates must list positive numbers, not '"
                   + line.sampleRates + "'";

        options.sampleRates = *rates;
    }

    if (!line.blockSizes.empty())
    {
        const auto sizes = parseWholeNumberList(line.blockSizes);

        if (!sizes.has_value())
            return "--block-sizes must list positive whole numbers, not '"
                   + line.blockSizes + "'";

        options.blockSizes = *sizes;
    }

    options.disabledTests = parseDisabledTests(line.disabledTests);
    tool.mode = runModeNamed(line.runMode).value_or(RunMode::perTest);

    if (line.noExternal)
        tool.externals = {.auval = false, .aaxval = false, .vst3Validator = false};
    else if (!line.externals.empty())
    {
        const auto externals = parseExternals(line.externals);

        if (!externals.has_value())
            return "--external must list auval, aaxval and/or vst3validator, not '"
                   + line.externals + "'";

        tool.externals = *externals;
    }

    return {};
}

// What a plugin that could not be validated at all reports, as one test.
TestResult setupError(std::string_view test, std::string message)
{
    auto result = TestResult();
    result.test = std::string(test);
    result.status = Status::error;
    result.messages.add(std::move(message));
    return result;
}

TestResult setupSkip(std::string_view test, std::string reason)
{
    auto result = setupError(test, std::move(reason));
    result.status = Status::skipped;
    return result;
}

Hosting::PluginDescription describeTarget(const std::string& target,
                                          PluginFormat format)
{
    auto description = Hosting::PluginDescription();
    description.format = format;
    description.path = target;
    description.classId = target;
    description.name = fs::path(target).filename().string();

    if (description.name.empty())
        description.name = target;

    return description;
}

void printResult(const Hosting::PluginDescription& plugin,
                 const TestResult& result,
                 int repeats)
{
    auto test = result.test;

    if (repeats > 1)
        test += " #" + std::to_string(result.repeat + 1);

    char line[512];
    std::snprintf(line,
                  sizeof line,
                  "%-5s %-34s %-28s %6" PRId64 " ms",
                  std::string(statusWord(result.status)).c_str(),
                  pluginLabel(plugin).c_str(),
                  test.c_str(),
                  result.durationMs);
    Console::print(line);

    // A failure's or an error's own lines, and a skip's reason, at once: the
    // full log is in --output-dir and the reports.
    if (result.status == Status::passed)
        return;

    for (const auto& message: result.messages)
        if (result.status == Status::skipped || message.starts_with("FAILED")
            || message.starts_with("ERROR") || &message == &result.messages.back())
            Console::print("      " + message);
}

std::string fileStem(const Hosting::PluginDescription& plugin)
{
    auto stem = eacp::Files::legalFileName(pluginLabel(plugin));
    std::replace(stem.begin(), stem.end(), ' ', '-');
    return stem;
}

bool writeText(const std::string& path, const std::string& text)
{
    try
    {
        // Creates the parent folders too.
        eacp::Files::writeFile(eacp::FilePath(path), text);
        return true;
    }
    catch (const std::exception& exception)
    {
        Console::printError("MSValidator: could not write " + path + ": "
                            + exception.what());
        return false;
    }
}

void writeReports(const Validator::RunReport& report, const ToolOptions& tool)
{
    if (!tool.junitXml.empty())
        writeText(tool.junitXml, Validator::toJUnitXml(report));

    if (!tool.jsonResults.empty())
    {
        auto json = std::string();

        if (report.plugins.size() == 1)
            json = Validator::toPluginvalJson(report, 0);
        else
        {
            json = "[\n";

            for (auto i = 0; i < report.plugins.size(); ++i)
                json += (i > 0 ? ",\n" : "") + Validator::toPluginvalJson(report, i);

            json += "\n]\n";
        }

        writeText(tool.jsonResults, json);
    }

    if (tool.outputDir.empty())
        return;

    for (auto i = 0; i < report.plugins.size(); ++i)
    {
        auto single = report;
        single.plugins = {report.plugins[i]};

        const auto stem =
            fs::path(tool.outputDir) / fileStem(report.plugins[i].plugin);

        writeText(stem.string() + ".txt", Validator::toTextLog(single));
        writeText(stem.string() + ".json", Validator::toPluginvalJson(report, i));
    }
}

int listTests(const Vector<std::string>& arguments)
{
    auto strictness = 5;
    auto cli = eacp::Args::Parser {
        "MSValidator list-tests", "Lists the tests, and which run at a strictness."};
    cli.option("--strictness-level", strictness, "1 to 10").atLeast(1).atMost(10);

    if (const auto code = cli.exitCodeFor(cli.parse(arguments)))
        return *code;

    auto options = Validator::Options();
    options.strictness = strictness;

    for (const auto& test: Validator::coreTests())
    {
        const auto runs = test.level <= strictness;
        char line[256];
        std::snprintf(line,
                      sizeof line,
                      "%-28s level %2d%s%s",
                      test.name.c_str(),
                      test.level,
                      test.needsGui ? ", GUI" : "",
                      runs ? "" : "  (not at this strictness)");
        Console::print(line);

        if (runs)
            Console::print("    " + test.describe(strictness));
    }

    Console::print("auval      external: every Audio Unit, on macOS");
    Console::print("aaxval     external: every .aaxplugin, with --aax-tools");

    if (strictness < vst3ValidatorLevel)
        Console::print("vst3 validator  external, level 5  (not at this strictness)");
    else if (strictness == vst3ValidatorLevel)
        Console::print("vst3 validator  external: every VST3, Steinberg's validator");
    else
        Console::print("vst3 validator  external: every VST3, Steinberg's validator "
                       "with its extensive tests (-e)");
    return exitAllPassed;
}

int validate(const Vector<std::string>& arguments,
             const Validator::EditorSupport& editors)
{
    auto line = CommandLine();
    line.tool.jobs = Hosting::defaultWorkerJobCount();

    auto cli = eacp::Args::Parser {"MSValidator", helpText("Description.txt")};
    declareOptions(cli, line);

    if (const auto code = cli.exitCodeFor(cli.parse(arguments)))
        return *code;

    if (const auto problem = finish(line); !problem.empty())
        return cli.fail(problem);

    auto& tool = line.tool;
    auto& options = tool.validation;
    const auto seedGiven = options.seed != 0;
    options.seed = Validator::resolveSeed(options.seed);

    tool.command = "MSValidator " + Strings::join(arguments, " ");

    if (!seedGiven)
        tool.command += " --random-seed " + seedText(options.seed);

    if (tool.paths.empty())
        return cli.fail("nothing to validate");

    auto formats = Hosting::FormatManager();
    formats.addDefaultFormats();

    const auto targets = expandTargets(formats, tool.paths);
    const auto inProcess = tool.mode == RunMode::inProcess;
    const auto started = nowMs();

    auto report = Validator::RunReport();
    report.command = tool.command;
    report.startTime = Validator::currentTimestamp();
    report.options = options;

    const auto discovered = scanTargets(
        formats, targets.hostable, inProcess, tool.jobs, options.timeoutMs);

    // Every plugin's report made up front, so they list in the order found.
    for (const auto& plugin: discovered.plugins)
        report.reportFor(plugin);

    for (const auto& unknown: targets.unknown)
        report.reportFor(describeTarget(unknown, PluginFormat::Unknown))
            .results.add(setupError("Scan",
                                    "ERROR: no plugin format claims this, or "
                                    "nothing is there"));

    for (const auto& failure: discovered.failures)
    {
        const auto message = failure.error.empty()
                                 ? std::string("the module holds no plugin")
                                 : failure.error;

        report.reportFor(describeTarget(failure.path, failure.format))
            .results.add(setupError("Scan", "ERROR: " + message));
    }

    const auto catalogue = Validator::coreTests();
    const auto jobs = Validator::planJobs(catalogue, discovered.plugins, options);

    auto settings = SchedulerSettings();
    settings.mode = tool.mode;
    settings.jobs = tool.jobs;
    settings.maxPerPlugin = tool.maxPerPlugin;
    settings.failFast = tool.failFast;
    settings.timeoutMs = options.timeoutMs;
    settings.executable = Hosting::currentExecutablePath();
    settings.aaxTools = tool.aaxTools;
    settings.vst3Validator = vst3ValidatorExecutable().value_or("");
    settings.strictness = options.strictness;
    settings.verbose = options.verbose;
    settings.editors = editors;

    auto scheduler = Scheduler(formats, catalogue, settings);
    scheduler.addJobs(jobs);

    auto externalCount = 0;

    // Steinberg's validator, where pluginval runs it: over every VST3 at
    // strictness 5 and up, unless disabled by name. A build without the
    // validator beside it reports the test as skipped.
    if (tool.externals.vst3Validator && options.strictness >= vst3ValidatorLevel
        && !Validator::isDisabled(options, vst3ValidatorTestName))
    {
        for (const auto& plugin: discovered.plugins)
        {
            if (plugin.format != PluginFormat::VST3)
                continue;

            if (settings.vst3Validator.empty())
                report.reportFor(plugin).results.add(
                    setupSkip(vst3ValidatorTestName,
                              "skipped: this MSValidator has no VST 3 validator "
                              "(vst3validator) beside it"));
            else
            {
                scheduler.addVST3Validator(plugin, options.seed);
                ++externalCount;
            }
        }
    }

    if (tool.externals.auval)
    {
        for (const auto& plugin: discovered.plugins)
        {
            if (plugin.format == PluginFormat::AU)
            {
                scheduler.addAuval(plugin, options.seed);
                ++externalCount;
            }
        }
    }

    for (const auto& bundle: targets.aaxBundles)
    {
        const auto plugin = describeAAXBundle(bundle);
        auto& aaxReport = report.reportFor(plugin);

        if (!tool.externals.aaxval)
            aaxReport.results.add(
                setupSkip(aaxvalTestName, "skipped: aaxval is not selected"));
        else if (tool.aaxTools.empty())
            aaxReport.results.add(setupSkip(
                aaxvalTestName,
                "skipped: aaxval needs your AAX Validator folder (--aax-tools)"));
        else
        {
            scheduler.addAAXVal(plugin, options.seed);
            ++externalCount;
        }
    }

    Console::print(Strings::concat("MSValidator: ",
                                   discovered.plugins.size(),
                                   " plugin(s), ",
                                   jobs.size(),
                                   " test job(s) and ",
                                   externalCount,
                                   " external; ",
                                   toString(tool.mode),
                                   ", ",
                                   tool.jobs,
                                   " worker(s); strictness ",
                                   options.strictness,
                                   "; seed ",
                                   seedText(options.seed)));

    // The workers decide the same way in the same environment.
    if (!options.skipGuiTests && !editors.available())
        Console::print("MSValidator: the editor tests open no editor: "
                       + editors.whyUnavailable());

    for (const auto& plugin: report.plugins)
        for (const auto& result: plugin.results)
            printResult(plugin.plugin, result, 1);

    // Each plugin's wall clock, from its first job's start to its last one's end.
    auto spans = std::map<std::string, std::pair<std::int64_t, std::int64_t>>();

    scheduler.onResult =
        [&](const Hosting::PluginDescription& plugin, const TestResult& result)
    {
        const auto now = nowMs();
        auto& span = spans.try_emplace(pluginKey(plugin), now, now).first->second;
        span.first = std::min(span.first, now - result.durationMs);
        span.second = now;

        report.reportFor(plugin).results.add(result);
        printResult(plugin, result, options.repeats);
    };

    // Not a result: the exit code stays the tests' alone.
    auto warnings = 0;

    scheduler.onWarning =
        [&](const Hosting::PluginDescription& plugin, const std::string& warning)
    {
        ++warnings;
        report.reportFor(plugin).warnings.add(warning);
        Console::print("WARN  " + pluginLabel(plugin));
        Console::print("      " + warning);
    };

    if (options.verbose)
    {
        scheduler.onEvent = [](const Hosting::PluginDescription& plugin,
                               const Validator::Event& event)
        {
            if (event.kind == Validator::EventKind::log
                || event.kind == Validator::EventKind::failure)
                Console::print("    [" + plugin.name + "] " + event.text);
        };

        scheduler.onWorkerOutput =
            [](const Hosting::PluginDescription& plugin, std::string_view text)
        { Console::print("    [" + plugin.name + " output] " + std::string(text)); };
    }

    scheduler.run();

    for (auto& plugin: report.plugins)
    {
        const auto found = spans.find(pluginKey(plugin.plugin));

        if (found != spans.end())
            plugin.durationMs = found->second.second - found->second.first;
    }

    report.durationMs = nowMs() - started;
    writeReports(report, tool);

    auto summary = Validator::Summary();

    for (const auto& plugin: report.plugins)
    {
        const auto counts = Validator::summarise(plugin.results);
        summary.tests += counts.tests;
        summary.passed += counts.passed;
        summary.failed += counts.failed;
        summary.errors += counts.errors;
        summary.skipped += counts.skipped;
    }

    char text[256];
    std::snprintf(text,
                  sizeof text,
                  "MSValidator: %d test(s): %d passed, %d failed, %d error(s), %d "
                  "skipped, in %.1f s (%d worker process(es), at most %d at once)",
                  summary.tests,
                  summary.passed,
                  summary.failed,
                  summary.errors,
                  summary.skipped,
                  static_cast<double>(report.durationMs) / 1000.0,
                  scheduler.workersLaunched(),
                  scheduler.peakWorkers());
    Console::print(text);

    if (warnings > 0)
        Console::print(Strings::concat("MSValidator: ",
                                       warnings,
                                       " warning(s), outside any test (WARN "
                                       "above); they fail nothing"));

    if (summary.failed > 0 || summary.errors > 0)
    {
        Console::print("MSValidator: to repeat this run: " + tool.command);
        return exitSomethingFailed;
    }

    return exitAllPassed;
}
} // namespace

int runFromCommandLine(const Validator::EditorSupport& editors)
{
    auto formats = Hosting::FormatManager();
    formats.addDefaultFormats();

    // Workers first: their command lines are the protocols', not the tool's.
    if (const auto code = ScanProtocol::runScanWorkerIfRequested(formats))
        return *code;

    const auto catalogue = Validator::coreTests();

    if (const auto code = runValidateWorkerIfRequested(formats, catalogue, editors))
        return *code;

    if (const auto code = runAAXWorkerIfRequested())
        return *code;

    auto arguments = storedArguments();

    if (!arguments.empty() && arguments[0] == "list-tests")
    {
        arguments.erase(arguments.begin());
        return listTests(arguments);
    }

    if (!arguments.empty() && arguments[0] == "validate")
        arguments.erase(arguments.begin());

    return validate(arguments, editors);
}

} // namespace MakeASound::MSValidator
