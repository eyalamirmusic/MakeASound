#include "CommandLine.h"

#include <MakeASound/Hosting/Workers/WorkerPool.h>

#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <ResEmbed/ResEmbed.h>

#include <cstdio>

namespace MakeASound::MSValidator
{

namespace
{
namespace Strings = eacp::Strings;

std::string seedText(std::int64_t seed)
{
    return Strings::format("0x{:x}", static_cast<std::uint64_t>(seed));
}

// A number as parseNumberList reads it back: the shortest of 15 significant
// digits (snprintf, since std::format's floating point needs macOS 13.3).
std::string numberText(double number)
{
    char text[64];
    std::snprintf(text, sizeof text, "%.15g", number);
    return text;
}

std::string numberText(int number)
{
    return std::to_string(number);
}

template <typename Number>
std::string listText(const Vector<Number>& numbers)
{
    auto items = Vector<std::string>();

    for (const auto number: numbers)
        items.add(numberText(number));

    return Strings::join(items, ",");
}

std::string externalsText(const ExternalSelection& externals)
{
    auto items = Vector<std::string>();

    if (externals.auval)
        items.add("auval");

    if (externals.aaxval)
        items.add("aaxval");

    if (externals.vst3Validator)
        items.add("vst3validator");

    return Strings::join(items, ",");
}

void addOption(Vector<std::string>& arguments,
               std::string_view name,
               std::string value)
{
    arguments.add(std::string(name));
    arguments.add(std::move(value));
}
} // namespace

std::string helpText(const std::string& name)
{
    return Strings::trim(ResEmbed::get(name, "MSValidatorHelp").toStringView());
}

void declareOptions(eacp::Args::Parser& cli, CommandLineInput& line)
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
    cli.option("--tests",
               line.tests,
               "run only these tests, comma-separated (not a pluginval option; "
               "list-tests names them)")
        .hint("<list>")
        .defaultText("every test");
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

std::string finishOptions(CommandLineInput& line)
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

    tool.tests = splitList(line.tests);

    if (auto problem = resolveTestNames(tool.tests); !problem.empty())
        return problem;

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

ParsedOptions parseToolOptions(const Vector<std::string>& arguments)
{
    auto line = CommandLineInput();
    line.tool.jobs = Hosting::defaultWorkerJobCount();

    auto cli = eacp::Args::Parser {"MSValidator"};
    declareOptions(cli, line);

    const auto result = cli.parse(arguments);

    if (result.help)
        return {.problem = "help"};

    if (!result.ok)
        return {.problem = result.error};

    if (auto problem = finishOptions(line); !problem.empty())
        return {.problem = std::move(problem)};

    return {.options = std::move(line.tool)};
}

Vector<std::string> argumentsFor(const ToolOptions& options)
{
    const auto defaults = ToolOptions();
    const auto& validation = options.validation;
    const auto& standard = defaults.validation;
    auto arguments = Vector<std::string>();

    if (validation.strictness != standard.strictness)
        addOption(
            arguments, "--strictness-level", std::to_string(validation.strictness));

    if (validation.timeoutMs != standard.timeoutMs)
        addOption(arguments, "--timeout-ms", std::to_string(validation.timeoutMs));

    if (validation.repeats != standard.repeats)
        addOption(arguments, "--repeat", std::to_string(validation.repeats));

    if (validation.randomise)
        arguments.add("--randomise");

    if (validation.seed != 0)
        addOption(arguments, "--random-seed", seedText(validation.seed));

    if (validation.sampleRates != standard.sampleRates)
        addOption(arguments, "--sample-rates", listText(validation.sampleRates));

    if (validation.blockSizes != standard.blockSizes)
        addOption(arguments, "--block-sizes", listText(validation.blockSizes));

    if (validation.skipGuiTests)
        arguments.add("--skip-gui-tests");

    if (!validation.disabledTests.empty())
        addOption(arguments,
                  "--disabled-tests",
                  Strings::join(validation.disabledTests, ","));

    if (!options.tests.empty())
        addOption(arguments, "--tests", Strings::join(options.tests, ","));

    if (validation.verbose)
        arguments.add("--verbose");

    if (!options.outputDir.empty())
        addOption(arguments, "--output-dir", options.outputDir);

    if (!options.junitXml.empty())
        addOption(arguments, "--junit-xml", options.junitXml);

    if (!options.jsonResults.empty())
        addOption(arguments, "--json-results", options.jsonResults);

    if (options.jobs != Hosting::defaultWorkerJobCount())
        addOption(arguments, "--jobs", std::to_string(options.jobs));

    if (options.mode != RunMode::perTest)
        addOption(arguments, "--run-mode", std::string(toString(options.mode)));

    if (options.maxPerPlugin != defaults.maxPerPlugin)
        addOption(
            arguments, "--max-per-plugin", std::to_string(options.maxPerPlugin));

    if (options.failFast)
        arguments.add("--fail-fast");

    const auto& externals = options.externals;

    if (!externals.auval && !externals.aaxval && !externals.vst3Validator)
        arguments.add("--no-external");
    else if (!externals.auval || !externals.aaxval || !externals.vst3Validator)
        addOption(arguments, "--external", externalsText(externals));

    if (!options.aaxTools.empty())
        addOption(arguments, "--aax-tools", options.aaxTools);

    for (const auto& path: options.paths)
        arguments.add(path);

    return arguments;
}

std::string commandLineFor(const ToolOptions& options)
{
    auto text = std::string("MSValidator");

    for (const auto& argument: argumentsFor(options))
        text += " " + quoteArgument(argument);

    return text;
}

ToolOptions reproOptionsFor(const ToolOptions& run,
                            const Hosting::PluginDescription& plugin,
                            std::string_view test)
{
    auto repro = ToolOptions();
    auto& validation = repro.validation;

    validation.strictness = run.validation.strictness;
    validation.seed = run.validation.seed;
    validation.sampleRates = run.validation.sampleRates;
    validation.blockSizes = run.validation.blockSizes;
    validation.timeoutMs = run.validation.timeoutMs;

    repro.paths = {plugin.path};
    repro.tests = {std::string(test)};
    repro.mode = run.mode;
    repro.jobs = Hosting::defaultWorkerJobCount();

    if (test == aaxvalTestName)
        repro.aaxTools = run.aaxTools;

    return repro;
}

std::string reproCommandFor(const ToolOptions& run,
                            const Hosting::PluginDescription& plugin,
                            std::string_view test)
{
    return commandLineFor(reproOptionsFor(run, plugin, test));
}

} // namespace MakeASound::MSValidator
