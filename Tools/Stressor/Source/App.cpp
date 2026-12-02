#include "App.h"
#include "CommandLine.h"
#include "External.h"
#include "Session.h"
#include "ToolOptions.h"
#include "WorkerProtocol.h"

#include <MakeASound/Hosting/Workers/WorkerPool.h>
#include <MakeASound/Validator/MakeASoundValidator.h>

#include <ScanProtocol/ScanWorker.h>

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <cinttypes>
#include <cstdio>

namespace MakeASound::Stressor
{

namespace
{
namespace Console = eacp::Console;
namespace Strings = eacp::Strings;

using Validator::Status;
using Validator::TestResult;

// Exit codes besides Args::badArguments (2).
constexpr auto exitAllPassed = 0;
constexpr auto exitSomethingFailed = 1;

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

int listTests(const Vector<std::string>& arguments)
{
    auto strictness = defaultStrictness;
    auto cli = eacp::Args::Parser {
        "Stressor list-tests", "Lists the tests, and which run at a strictness."};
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

    const auto vst3Validator = std::string(
        vst3ValidatorExecutable().has_value() ? "" : "; not in this build");

    if (strictness < vst3ValidatorLevel)
        Console::print("vst3 validator  external, level 5, with --external "
                       "vst3validator  (not at this strictness)");
    else if (strictness == vst3ValidatorLevel)
        Console::print("vst3 validator  external, with --external vst3validator: "
                       "every VST3, Steinberg's validator"
                       + vst3Validator);
    else
        Console::print("vst3 validator  external, with --external vst3validator: "
                       "every VST3, Steinberg's validator with its extensive "
                       "tests (-e)"
                       + vst3Validator);

    return exitAllPassed;
}

// What the session's run looks like on stdout: the plan, each result as it
// lands, and the summary.
void printPlan(const Session& session, const Validator::EditorSupport& editors)
{
    const auto& tool = session.options();
    const auto& options = tool.validation;

    Console::print(Strings::concat("Stressor: ",
                                   session.plugins().size(),
                                   " plugin(s), ",
                                   session.testJobs(),
                                   " test job(s) and ",
                                   session.externalJobs(),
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
        Console::print("Stressor: the editor tests open no editor: "
                       + editors.whyUnavailable());

    // The setup results: targets that could not be scanned, externals skipped.
    for (const auto& plugin: session.report().plugins)
        for (const auto& result: plugin.results)
            printResult(plugin.plugin, result, 1);
}

int printSummary(const Session& session)
{
    const auto summary = session.summary();

    char text[256];
    std::snprintf(text,
                  sizeof text,
                  "Stressor: %d test(s): %d passed, %d failed, %d error(s), %d "
                  "skipped, in %.1f s (%d worker process(es), at most %d at once)",
                  summary.tests,
                  summary.passed,
                  summary.failed,
                  summary.errors,
                  summary.skipped,
                  static_cast<double>(session.report().durationMs) / 1000.0,
                  session.workersLaunched(),
                  session.peakWorkers());
    Console::print(text);

    if (session.warnings() > 0)
        Console::print(Strings::concat("Stressor: ",
                                       session.warnings(),
                                       " warning(s), outside any test (WARN "
                                       "above); they fail nothing"));

    if (summary.failed > 0 || summary.errors > 0)
    {
        Console::print("Stressor: to repeat this run: " + session.options().command);
        return exitSomethingFailed;
    }

    return exitAllPassed;
}

int validate(const Vector<std::string>& arguments,
             const Validator::EditorSupport& editors)
{
    auto line = CommandLineInput();
    line.tool.jobs = Hosting::defaultWorkerJobCount();

    auto cli = eacp::Args::Parser {"Stressor", helpText("Description.txt")};
    declareOptions(cli, line);

    if (const auto code = cli.exitCodeFor(cli.parse(arguments)))
        return *code;

    if (const auto problem = finishOptions(line); !problem.empty())
        return cli.fail(problem);

    auto& tool = line.tool;

    // As given, each argument quoted so the line pastes back into a shell
    // ("Plugin info", a path with spaces); the session adds the seed it
    // picks when none was.
    tool.command = "Stressor";

    for (const auto& argument: arguments)
        tool.command += " " + quoteArgument(argument);

    if (tool.paths.empty())
        return cli.fail("nothing to validate");

    const auto repeats = tool.validation.repeats;
    const auto verbose = tool.validation.verbose;

    auto session = Session(std::move(tool), editors);

    session.onPlanned = [&] { printPlan(session, editors); };

    session.onResult =
        [repeats](const Hosting::PluginDescription& plugin, const TestResult& result)
    { printResult(plugin, result, repeats); };

    session.onWarning =
        [](const Hosting::PluginDescription& plugin, const std::string& warning)
    {
        Console::print("WARN  " + pluginLabel(plugin));
        Console::print("      " + warning);
    };

    if (verbose)
    {
        session.onLog = [](const Hosting::PluginDescription& plugin,
                           std::string_view text,
                           LogSource source)
        {
            if (source == LogSource::test)
                Console::print("    [" + plugin.name + "] " + std::string(text));
            else
                Console::print("    [" + plugin.name + " output] "
                               + std::string(text));
        };
    }

    session.start();

    while (!session.isFinished())
    {
        session.poll();

        // Until a worker speaks, ends or comes due; the bound only caps a
        // missed wake.
        if (!session.isFinished())
            session.waitForActivity(1000);
    }

    return printSummary(session);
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

} // namespace MakeASound::Stressor
