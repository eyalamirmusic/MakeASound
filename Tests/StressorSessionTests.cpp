// Stressor's Session and TargetScanner driven directly, with the built
// Stressor as their validation and scan worker: a run over a fixture from
// idle to finished out of process and in process, every callback on the
// polling thread; a cancelled run; --tests limiting a run, through the session
// and through the tool; and the pollable scanner listing a module's plugins
// and a target that cannot be scanned.

#include "StressorToolHelpers.h"

#include <Discovery.h>
#include <Session.h>

#include <ScanProtocol/ScanWorker.h>

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <string>
#include <thread>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

namespace StressorSessionTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Stressor;
using namespace StressorToolHelpers;

std::string effect()
{
    return bundleIn(MAKEASOUND_HOST_FIXTURE_VST3_DIR, "HostFixtureEffect");
}

std::string instrument()
{
    return bundleIn(MAKEASOUND_HOST_FIXTURE_VST3_DIR, "HostFixtureInstrument");
}

std::string missing()
{
    return (caseFolder("session-missing") / "Nothing.vst3").string();
}

// Quick options over `paths`: no editor tests, no externals, a fixed seed.
ToolOptions quickOptions(const Vector<std::string>& paths, RunMode mode)
{
    auto options = ToolOptions();
    options.paths = paths;
    options.mode = mode;
    options.jobs = 2;
    options.externals = {.auval = false};
    options.validation.strictness = 5;
    options.validation.seed = 0x2026;
    options.validation.skipGuiTests = true;
    options.validation.sampleRates = {44100.0};
    options.validation.blockSizes = {64};
    options.validation.timeoutMs = 60000;
    return options;
}

// What a session's callbacks saw, and whether each fired on the test's thread.
struct Recorder
{
    explicit Recorder(Session& sessionToWatch)
        : session(sessionToWatch)
    {
        session.onPluginFound = [this](const Hosting::PluginDescription&)
        {
            ++found;
            onThread();
        };

        session.onScanFailed =
            [this](const Hosting::PluginDescription&, const Validator::TestResult&)
        {
            ++scanFailures;
            onThread();
        };

        session.onPlanned = [this]
        {
            ++planned;
            states.add(std::string(toString(session.state())));
            onThread();
        };

        session.onJobStarted =
            [this](const Hosting::PluginDescription&, const Validator::Event&)
        {
            ++started;
            onThread();
        };

        session.onResult = [this](const Hosting::PluginDescription&,
                                  const Validator::TestResult& result)
        {
            results.add(result);
            onThread();
        };

        session.onFinished = [this]
        {
            ++finished;
            onThread();
        };
    }

    void onThread()
    {
        if (std::this_thread::get_id() != thread)
            offThread = true;
    }

    // start(), then poll until finished or `limitMs` passes, noting each state.
    bool run(int limitMs = 120000)
    {
        session.start();
        return drive(limitMs);
    }

    bool drive(int limitMs)
    {
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(limitMs);

        while (!session.isFinished())
        {
            if (std::chrono::steady_clock::now() > deadline)
                return false;

            const auto state = std::string(toString(session.state()));

            if (states.empty() || states.back() != state)
                states.add(state);

            session.poll();

            if (!session.isFinished())
                session.waitForActivity(100);
        }

        states.add(std::string(toString(session.state())));
        return true;
    }

    int count(Validator::Status status) const
    {
        auto total = 0;

        for (const auto& result: results)
            total += result.status == status ? 1 : 0;

        return total;
    }

    bool visited(std::string_view state) const
    {
        for (const auto& seen: states)
            if (seen == state)
                return true;

        return false;
    }

    Session& session;
    std::thread::id thread = std::this_thread::get_id();
    bool offThread = false;

    int found = 0;
    int scanFailures = 0;
    int planned = 0;
    int started = 0;
    int finished = 0;
    Vector<Validator::TestResult> results;
    Vector<std::string> states;
};

void useBuiltWorkers(Session& session)
{
    session.setWorkerExecutable(MAKEASOUND_STRESSOR);
    session.setScanWorkerCommand(
        ScanProtocol::workerCommandFor(MAKEASOUND_STRESSOR));
}

void printResults(const Recorder& recorder)
{
    for (const auto& result: recorder.results)
    {
        std::printf(
            "%s: %d\n", result.test.c_str(), static_cast<int>(result.status));

        for (const auto& message: result.messages)
            std::printf("    %s\n", message.c_str());
    }
}

auto tEndToEnd = test("StressorSession/runsAFixtureFromIdleToFinished") = []
{
    const auto folder = caseFolder("session-end-to-end");
    auto options = quickOptions({effect(), missing()}, RunMode::perTest);
    options.tests = {"Open plugin (cold)", "Plugin info"};
    options.jsonResults = (folder / "report.json").string();

    auto session = Session(options);
    useBuiltWorkers(session);
    auto recorder = Recorder(session);

    check(session.state() == SessionState::idle);
    check(recorder.run(), "the run finishes");

    if (recorder.count(Validator::Status::passed) != 2)
        printResults(recorder);

    check(session.problem().empty(), session.problem());
    check(!session.wasCancelled());
    check(!recorder.offThread, "every callback fires on the polling thread");

    check(recorder.visited("scanning"));
    check(recorder.visited("running"));
    check(recorder.states.back() == "finished");
    check(recorder.planned == 1 && recorder.finished == 1);

    check(recorder.found == 1, "the effect's one class is found");
    check(recorder.scanFailures == 1, "the missing bundle fails its scan");
    check(session.plugins().size() == 1);

    check(session.testJobs() == 2 && session.externalJobs() == 0);
    check(recorder.started == 2);
    check(recorder.results.size() == 2);
    check(recorder.count(Validator::Status::passed) == 2);
    check(session.done() == 2 && session.total() == 2);

    const auto summary = session.summary();
    check(summary.passed == 2 && summary.errors == 1, "the scan error counts");
    check(session.workersLaunched() >= 2);

    // The seed and the command, from the options.
    check(session.options().validation.seed == 0x2026);
    check(contains(session.options().command, "--tests"), session.options().command);

    // Two plugins' reports, the effect's and the missing bundle's.
    const auto report = readJson(folder / "report.json");
    check(report.isArray() && report.asArray().size() == 2);
};

auto tInProcess = test("StressorSession/runsAFixtureInProcess") = []
{
    auto options = quickOptions({effect()}, RunMode::inProcess);
    options.tests = {"Plugin info"};

    auto session = Session(options);
    auto recorder = Recorder(session);

    check(recorder.run(), "the run finishes");
    check(!recorder.offThread);
    check(recorder.results.size() == 1);
    check(recorder.count(Validator::Status::passed) == 1);
    check(recorder.results.size() == 1 && recorder.results[0].test == "Plugin info");
    check(session.workersLaunched() == 0, "nothing runs in a worker");
};

auto tCancel = test("StressorSession/aCancelledRunSkipsWhatItDidNotReport") = []
{
    auto options = quickOptions({effect()}, RunMode::perTest);
    options.jobs = 1;
    options.validation.strictness = 10;

    auto session = Session(options);
    useBuiltWorkers(session);
    auto recorder = Recorder(session);

    // Stops the run from inside poll(), on the first result.
    session.onResult =
        [&](const Hosting::PluginDescription&, const Validator::TestResult& result)
    {
        recorder.results.add(result);

        if (recorder.results.size() == 1)
            session.cancel("skipped: stopped by the test");
    };

    check(recorder.run(), "a cancelled run finishes");
    check(session.wasCancelled());
    check(session.testJobs() > 2);

    // Every job is reported, each after the first skipped with the reason.
    check(session.done() == session.total());
    check(recorder.results.size() == session.testJobs());
    check(recorder.count(Validator::Status::skipped) >= session.testJobs() - 1);

    auto reasoned = 0;

    for (const auto& result: recorder.results)
        for (const auto& message: result.messages)
            reasoned += contains(message, "stopped by the test") ? 1 : 0;

    check(reasoned >= session.testJobs() - 1);
};

auto tCancelBeforeStart = test("StressorSession/aCancelBeforeStartFinishes") = []
{
    auto session = Session(quickOptions({effect()}, RunMode::perTest));
    auto recorder = Recorder(session);

    session.cancel();
    check(session.isFinished() && session.wasCancelled());
    check(recorder.finished == 0, "nothing fires outside poll()");

    session.poll();
    check(recorder.finished == 1);
    check(recorder.results.empty());
};

auto tUnknownTest = test("StressorSession/anUnknownTestIsASetupProblem") = []
{
    auto options = quickOptions({effect()}, RunMode::perTest);
    options.tests = {"No such test"};

    auto session = Session(options);
    session.start();

    check(session.isFinished());
    check(contains(session.problem(), "No such test"), session.problem());
    check(contains(session.problem(), "Plugin info"), session.problem());
};

auto tToolTests = test("StressorSession/theToolRunsOnlyTheTestsNamed") = []
{
    const auto folder = caseFolder("session-tool-tests");
    const auto json = folder / "report.json";
    const auto run = runTool({"validate",
                              "--skip-gui-tests",
                              "--no-external",
                              "--random-seed",
                              "0x2026",
                              "--tests",
                              "plugin info,Open plugin (cold)",
                              "--json-results",
                              json.string(),
                              effect()});

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(contains(run.output(), "2 test job(s)"), run.output());

    const auto report = readJson(json);
    check(report.isObject() && report["tests"].asArray().size() == 2);
    check(statusOf(report, "Plugin info") == "passed");
    check(statusOf(report, "Open plugin (cold)") == "passed");

    const auto unknown = runTool({"--tests", "No such test", effect()});
    check(unknown.exitCode() == 2);
    check(contains(unknown.output() + unknown.process.errorOutput, "Plugin info"));
    check(contains(runTool({"--help"}).output(), "--tests"));
};

auto tScanner = test("StressorSession/thePollableScannerListsThePlugins") = []
{
    auto formats = Hosting::FormatManager();
    formats.addDefaultFormats();

    auto scanner = TargetScanner(formats);
    scanner.setWorkerCommand(ScanProtocol::workerCommandFor(MAKEASOUND_STRESSOR));

    auto found = Vector<std::string>();
    auto failed = Vector<std::string>();
    auto finished = 0;
    const auto thread = std::this_thread::get_id();
    auto offThread = false;

    scanner.onPluginFound = [&](const Hosting::PluginDescription& plugin)
    {
        found.add(plugin.name);
        offThread = offThread || std::this_thread::get_id() != thread;
    };

    scanner.onScanFailed = [&](const Hosting::ModuleScan& scan)
    {
        failed.add(scan.path);
        offThread = offThread || std::this_thread::get_id() != thread;
    };

    scanner.onFinished = [&] { ++finished; };

    const auto targets = Vector<std::string> {instrument(), missing(), effect()};
    scanner.start(targets, false, 2, 60000);
    check(scanner.isRunning() && scanner.total() == 3);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);

    while (scanner.isRunning() && std::chrono::steady_clock::now() < deadline)
    {
        scanner.poll();

        if (scanner.isRunning())
            scanner.waitForActivity(100);
    }

    check(!scanner.isRunning());
    check(finished == 1);
    check(!offThread);
    check(scanner.completed() == 3);
    check(found.size() == 2);
    check(failed.size() == 1 && failed[0] == missing());

    // In the order the targets were given, whatever order the scans ended in.
    const auto& result = scanner.result();
    check(result.plugins.size() == 2);
    check(result.plugins.size() == 2 && result.plugins[0].path == instrument());
    check(result.plugins.size() == 2 && result.plugins[1].path == effect());
    check(result.failures.size() == 1);
};

// No host format loads AAX, and Stressor runs no AAX validator: an .aaxplugin
// named on the command line is an unknown target, and one in a folder is not
// looked into.
auto tAAXBundle = test("StressorSession/anAAXBundleIsAnUnknownTarget") = []
{
    auto formats = Hosting::FormatManager();
    formats.addDefaultFormats();

    const auto folder = caseFolder("session-aaxplugin");
    const auto bundle = folder / "Effect.aaxplugin";
    fs::create_directories(bundle / "Contents");

    const auto named = expandTargets(formats, {bundle.string()});
    check(named.hostable.empty());
    check(named.unknown.size() == 1 && named.unknown[0] == bundle.string());

    const auto inFolder = expandTargets(formats, {folder.string()});
    check(inFolder.hostable.empty() && inFolder.unknown.empty());
};

} // namespace StressorSessionTests
