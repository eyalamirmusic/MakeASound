#include "App.h"
#include "CommandLine.h"
#include "External.h"
#include "LiveStatus.h"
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

// A test's name as the results list it: "#2" after it when a run repeats.
std::string testLabel(std::string_view test, int repeat, int repeats)
{
    auto label = std::string(test);

    if (repeats > 1)
        label += " #" + std::to_string(repeat + 1);

    return label;
}

// What keys one job in the running list: its plugin, test and repeat.
std::string runningKey(const Hosting::PluginDescription& plugin,
                       std::string_view test,
                       int repeat)
{
    return pluginKey(plugin) + "\n" + std::string(test) + "\n"
           + std::to_string(repeat);
}

void printResult(LiveConsole& out,
                 const Hosting::PluginDescription& plugin,
                 const TestResult& result,
                 int repeats)
{
    const auto test = testLabel(result.test, result.repeat, repeats);

    char line[512];
    std::snprintf(line,
                  sizeof line,
                  "%-5s %-34s %-28s %6" PRId64 " ms",
                  std::string(statusWord(result.status)).c_str(),
                  pluginLabel(plugin).c_str(),
                  test.c_str(),
                  result.durationMs);
    out.print(line);

    // A failure's or an error's own lines, and a skip's reason, at once: the
    // full log is in --output-dir and the reports.
    if (result.status == Status::passed)
        return;

    for (const auto& message: result.messages)
        if (result.status == Status::skipped || message.starts_with("FAILED")
            || message.starts_with("ERROR") || &message == &result.messages.back())
            out.print("      " + message);
}

// A job starting: on a terminal it joins the status line; elsewhere it is a
// line of its own, in the results' columns, so a log shows what ran (and what
// was running when a run hung).
void printStarted(LiveConsole& out,
                  const Hosting::PluginDescription& plugin,
                  const Validator::Event& event,
                  int repeats)
{
    const auto test = testLabel(event.test, event.repeat, repeats);

    if (out.isLive())
    {
        out.jobStarted(
            runningKey(plugin, event.test, event.repeat), pluginLabel(plugin), test);
        return;
    }

    char line[512];
    std::snprintf(line,
                  sizeof line,
                  "%-5s %-34s %s",
                  "RUN",
                  pluginLabel(plugin).c_str(),
                  test.c_str());
    out.print(line);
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

    const auto vst3Validator =
        std::string(vst3ValidatorBuiltIn() ? "" : "; not in this build");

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
void printPlan(LiveConsole& out,
               const Session& session,
               const Validator::EditorSupport& editors)
{
    const auto& tool = session.options();
    const auto& options = tool.validation;

    out.print(Strings::concat("Stressor: ",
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
        out.print("Stressor: the editor tests open no editor: "
                  + editors.whyUnavailable());

    // The setup results: targets that could not be scanned, externals skipped.
    for (const auto& plugin: session.report().plugins)
        for (const auto& result: plugin.results)
            printResult(out, plugin.plugin, result, 1);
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

    // What runs now: a status line under the results on a terminal, a RUN line
    // per job elsewhere.
    auto out = LiveConsole(wantsLiveStatus());

    session.onPlanned = [&]
    {
        out.setProgress(session.done(), session.total());
        printPlan(out, session, editors);
    };

    session.onJobStarted =
        [&](const Hosting::PluginDescription& plugin, const Validator::Event& event)
    { printStarted(out, plugin, event, repeats); };

    session.onResult =
        [&](const Hosting::PluginDescription& plugin, const TestResult& result)
    {
        // Drawn again under the result, without it.
        out.jobFinished(runningKey(plugin, result.test, result.repeat));
        out.setProgress(session.done(), session.total());
        printResult(out, plugin, result, repeats);
    };

    session.onWarning =
        [&](const Hosting::PluginDescription& plugin, const std::string& warning)
    {
        out.print("WARN  " + pluginLabel(plugin));
        out.print("      " + warning);
    };

    if (verbose)
    {
        session.onLog = [&](const Hosting::PluginDescription& plugin,
                            std::string_view text,
                            LogSource source)
        {
            if (source == LogSource::test)
                out.print("    [" + plugin.name + "] " + std::string(text));
            else
                out.print("    [" + plugin.name + " output] " + std::string(text));
        };
    }

    session.start();

    while (!session.isFinished())
    {
        session.poll();

        // The running tests' clocks tick on the status line.
        out.refresh();

        // Until a worker speaks, ends or comes due; the bound only caps a
        // missed wake, and on a terminal lets the status line's clocks tick.
        if (!session.isFinished())
            session.waitForActivity(out.isLive() ? 250 : 1000);
    }

    out.clear();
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
