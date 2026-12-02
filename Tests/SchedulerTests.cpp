// Stressor's Scheduler driven directly, over FakeValidateWorker, whose jobs'
// names say what each does (pass, fail, crash, die, hang, stubborn, slow:<ms>)
// and whose plugin's classId how the worker ends (exit-crash, exit-code,
// exit-hang): the workers per run mode, longest-first order, what a crash, a
// death or a timeout is pinned on, --fail-fast, the stop grace, a worker that
// ends badly after its last test, reported as a warning, cancel(), and a
// nested poll().

#include "TestFiles.h"

#include <Scheduler.h>
#include <WorkerProtocol.h>

#include <eacp/Core/Process/Process.h>

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <thread>

#ifndef MAKEASOUND_FAKE_VALIDATE_WORKER
#error "MAKEASOUND_FAKE_VALIDATE_WORKER must name the stand-in validation worker"
#endif

namespace SchedulerTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Stressor;

namespace fs = std::filesystem;

fs::path caseFolder(const std::string& name)
{
    return TestFiles::freshFolder("SchedulerTests", name);
}

bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

// A plugin of the fake's: its path is the case's folder, where a "hang" job
// writes its marker, and its classId may carry how the worker ends.
Hosting::PluginDescription fakePlugin(const fs::path& folder,
                                      const std::string& classId = "A")
{
    auto plugin = Hosting::PluginDescription();
    plugin.format = PluginFormat::VST3;
    plugin.path = folder.string();
    plugin.classId = classId;
    plugin.name = "Fake " + classId;
    return plugin;
}

Validator::Job jobFor(const Hosting::PluginDescription& plugin,
                      const std::string& test)
{
    auto job = Validator::Job();
    job.test = test;
    job.plugin = plugin;
    job.seed = 0x2026;
    return job;
}

Vector<Validator::Job> jobsFor(const Hosting::PluginDescription& plugin,
                               const Vector<std::string>& tests)
{
    auto jobs = Vector<Validator::Job>();

    for (const auto& test: tests)
        jobs.add(jobFor(plugin, test));

    return jobs;
}

// Quick and roomy: no test grace, no stop grace unless a case sets one, and a
// timeout no healthy fake job comes near.
SchedulerSettings settingsFor(RunMode mode, int jobs = 4)
{
    auto settings = SchedulerSettings();
    settings.mode = mode;
    settings.jobs = jobs;
    settings.timeoutMs = 10000;
    settings.graceMs = 0;
    settings.stopGraceMs = 0;
    settings.executable = MAKEASOUND_FAKE_VALIDATE_WORKER;
    return settings;
}

struct Reported
{
    std::string classId;
    Validator::TestResult result;
};

// Everything one run reported, in the order it did.
struct Outcome
{
    Vector<Reported> results;
    Vector<std::string> warnings;
    Vector<std::string> workerLines;
    int launched = 0;
    int peak = 0;
    std::int64_t elapsedMs = 0;

    const Validator::TestResult* find(std::string_view test) const
    {
        for (const auto& reported: results)
            if (reported.result.test == test)
                return &reported.result;

        return nullptr;
    }

    std::string statusOf(std::string_view test) const
    {
        const auto* result = find(test);
        return result != nullptr ? std::string(Validator::toString(result->status))
                                 : "(missing)";
    }

    std::string messagesOf(std::string_view test) const
    {
        const auto* result = find(test);
        auto text = std::string();

        if (result != nullptr)
            for (const auto& message: result->messages)
                text += message + "\n";

        return text;
    }

    // The tests in the order they reported, of one plugin or of all.
    Vector<std::string> order(const std::string& classId = {}) const
    {
        auto tests = Vector<std::string>();

        for (const auto& reported: results)
            if (classId.empty() || reported.classId == classId)
                tests.add(reported.result.test);

        return tests;
    }

    std::string allWarnings() const
    {
        auto text = std::string();

        for (const auto& warning: warnings)
            text += warning + "\n";

        return text;
    }
};

Outcome runJobs(const SchedulerSettings& settings,
                const Vector<Validator::Job>& jobs,
                std::function<std::int64_t(const Validator::Job&)> expected = {})
{
    const auto formats = Hosting::FormatManager();
    const auto catalogue = Validator::Catalogue();
    auto outcome = Outcome();

    auto scheduler = Scheduler(formats, catalogue, settings);
    scheduler.addJobs(jobs);
    scheduler.expectedDurationMs = std::move(expected);

    scheduler.onResult =
        [&](const Hosting::PluginDescription& plugin, const Validator::TestResult& result)
    { outcome.results.add({plugin.classId, result}); };

    scheduler.onWarning =
        [&](const Hosting::PluginDescription&, const std::string& warning)
    { outcome.warnings.add(warning); };

    scheduler.onWorkerOutput =
        [&](const Hosting::PluginDescription&, std::string_view line)
    { outcome.workerLines.add(std::string(line)); };

    const auto start = std::chrono::steady_clock::now();
    scheduler.run();
    outcome.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - start)
                            .count();

    outcome.launched = scheduler.workersLaunched();
    outcome.peak = scheduler.peakWorkers();
    return outcome;
}

// Whether a worker can be asked to stop here: SIGTERM on POSIX; never on
// Windows, whose windowless workers no request reaches (WorkerPool::stop).
// Probed in a folder of the case's own, since the probe's worker may write its
// marker there.
bool stopRequestsReachWorkers(const std::string& caseName)
{
    const auto folder = caseFolder(caseName + "-probe");
    auto request = WorkerRequest();
    request.jobs.add(jobFor(fakePlugin(folder), "hang"));

    auto options = eacp::Processes::ProcessOptions();
    options.executable = MAKEASOUND_FAKE_VALIDATE_WORKER;
    options.arguments = {std::string(validateArgument), encodeRequest(request)};
    options.captureOutput = true;
    options.killDescendants = true;
    options.noWindow = true;

    auto process = eacp::Processes::Process(std::move(options));
    const auto sent = process.launched() && process.requestStop();

    process.kill();
    process.wait();
    return sent;
}

bool markerWritten(const fs::path& folder)
{
    return fs::exists(folder / "terminated");
}

std::int64_t msSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - start)
        .count();
}

// A scheduler polled by hand, as a GUI's timer would, for the cases that stop
// a run part-way: it records into an Outcome, and the test of every `started`
// event, which onStarted sees too.
struct Driven
{
    Driven(const SchedulerSettings& settings, const Vector<Validator::Job>& jobs)
        : scheduler(formats, catalogue, settings)
    {
        scheduler.addJobs(jobs);

        scheduler.onResult = [this](const Hosting::PluginDescription& plugin,
                                    const Validator::TestResult& result)
        { outcome.results.add({plugin.classId, result}); };

        scheduler.onWarning =
            [this](const Hosting::PluginDescription&, const std::string& warning)
        { outcome.warnings.add(warning); };

        scheduler.onEvent =
            [this](const Hosting::PluginDescription&, const Validator::Event& event)
        {
            if (event.kind != Validator::EventKind::started)
                return;

            started.add(event.test);

            if (onStarted)
                onStarted(event.test);
        };
    }

    // Polls every few milliseconds until `done`, or `limitMs`; whether `done`.
    template <typename Done>
    bool pollUntil(const Done& done, int limitMs = 10000)
    {
        const auto start = std::chrono::steady_clock::now();

        while (msSince(start) < limitMs)
        {
            scheduler.poll();

            if (done())
                return true;

            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        return done();
    }

    bool pollUntilFinished(int limitMs = 10000)
    {
        return pollUntil([this] { return scheduler.isFinished(); }, limitMs);
    }

    bool allSkippedFor(std::string_view reason) const
    {
        for (const auto& reported: outcome.results)
            if (reported.result.status != Validator::Status::skipped
                || reported.result.messages.empty()
                || reported.result.messages.back() != reason)
                return false;

        return true;
    }

    Hosting::FormatManager formats;
    Validator::Catalogue catalogue;
    Scheduler scheduler;
    Outcome outcome;
    Vector<std::string> started;
    std::function<void(const std::string&)> onStarted;
};

std::string lastMessageOf(const Outcome& outcome, std::string_view test)
{
    const auto* result = outcome.find(test);

    if (result == nullptr || result->messages.empty())
        return "(none)";

    return result->messages.back();
}

auto tPerTest = test("Scheduler/perTestGivesEveryJobAWorkerOfItsOwn") = []
{
    const auto plugin = fakePlugin(caseFolder("per-test"));
    const auto outcome = runJobs(settingsFor(RunMode::perTest, 1),
                                 jobsFor(plugin, {"pass 1", "pass 2", "fail 3"}));

    check(outcome.order() == Vector<std::string> {"pass 1", "pass 2", "fail 3"});
    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.statusOf("pass 2") == "passed");
    check(outcome.statusOf("fail 3") == "failed");
    check(contains(outcome.messagesOf("pass 1"), "fake log line"));
    check(contains(outcome.messagesOf("fail 3"), "FAILED: a fake failure"));
    check(outcome.launched == 3);
    check(outcome.peak == 1);
    check(outcome.workerLines.size() == 3);

    for (const auto& line: outcome.workerLines)
        check(contains(line, "fake worker: 1 job(s)"), line);

    check(outcome.warnings.empty(), outcome.allWarnings());
};

auto tPerPlugin = test("Scheduler/perPluginGivesEachPluginOneWorker") = []
{
    const auto folder = caseFolder("per-plugin");
    const auto a = fakePlugin(folder, "A");
    const auto b = fakePlugin(folder, "B");

    auto jobs = Vector<Validator::Job>();
    jobs.add(jobFor(a, "pass 1"));
    jobs.add(jobFor(b, "pass 1"));
    jobs.add(jobFor(a, "pass 2"));
    jobs.add(jobFor(b, "fail 2"));
    jobs.add(jobFor(a, "pass 3"));

    const auto outcome = runJobs(settingsFor(RunMode::perPlugin, 2), jobs);

    check(outcome.launched == 2);
    check(outcome.results.size() == 5);
    check(outcome.order("A") == Vector<std::string> {"pass 1", "pass 2", "pass 3"});
    check(outcome.order("B") == Vector<std::string> {"pass 1", "fail 2"});

    auto sawA = false;
    auto sawB = false;

    for (const auto& line: outcome.workerLines)
    {
        sawA = sawA || contains(line, "3 job(s): pass 1|pass 2|pass 3");
        sawB = sawB || contains(line, "2 job(s): pass 1|fail 2");
    }

    check(sawA && sawB);
};

// Workers launch in descending order of their jobs' expected total, ties in
// the plan's order; one at a time, so the results come in that order.
auto tLongestFirst = test("Scheduler/longestFirstOrdersWorkersByExpectedDuration") = []
{
    const auto plugin = fakePlugin(caseFolder("longest-first"));
    const auto expected = [](const Validator::Job& job) -> std::int64_t
    {
        if (job.test == "pass b")
            return 30;

        if (job.test == "pass c" || job.test == "pass d")
            return 20;

        return 10;
    };

    const auto outcome =
        runJobs(settingsFor(RunMode::perTest, 1),
                jobsFor(plugin, {"pass a", "pass b", "pass c", "pass d"}),
                expected);

    check(outcome.order()
          == Vector<std::string> {"pass b", "pass c", "pass d", "pass a"});

    // Unset, the plan's order.
    const auto plain = runJobs(settingsFor(RunMode::perTest, 1),
                               jobsFor(plugin, {"pass a", "pass b", "pass c"}));
    check(plain.order() == Vector<std::string> {"pass a", "pass b", "pass c"});
};

auto tCrashPerTest = test("Scheduler/aCrashCostsOnlyItsTestPerTest") = []
{
    const auto plugin = fakePlugin(caseFolder("crash-per-test"));
    const auto outcome = runJobs(settingsFor(RunMode::perTest),
                                 jobsFor(plugin, {"pass 1", "crash 2", "pass 3"}));

    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.statusOf("pass 3") == "passed");
    check(outcome.statusOf("crash 2") == "error");

    const auto messages = outcome.messagesOf("crash 2");
    check(contains(messages, "crashed in this test"), messages);
    check(contains(messages, "fake worker crashing in crash 2"), messages);
    check(outcome.warnings.empty(), outcome.allWarnings());
};

// The crash is pinned on the job it happened in; the jobs after it go on in a
// new worker.
auto tCrashPerPlugin = test("Scheduler/aCrashRequeuesTheRestPerPlugin") = []
{
    const auto plugin = fakePlugin(caseFolder("crash-per-plugin"));
    const auto outcome =
        runJobs(settingsFor(RunMode::perPlugin),
                jobsFor(plugin, {"pass 1", "crash 2", "pass 3", "fail 4"}));

    check(outcome.order()
          == Vector<std::string> {"pass 1", "crash 2", "pass 3", "fail 4"});
    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.statusOf("crash 2") == "error");
    check(contains(outcome.messagesOf("crash 2"), "crashed in this test"));
    check(outcome.statusOf("pass 3") == "passed");
    check(outcome.statusOf("fail 4") == "failed");
    check(outcome.launched == 2);
    check(outcome.workerLines.size() == 2);

    if (outcome.workerLines.size() == 2)
        check(contains(outcome.workerLines[1], "2 job(s): pass 3|fail 4"),
              outcome.workerLines[1]);

    check(outcome.warnings.empty(), outcome.allWarnings());
};

// A worker that dies before it says anything of a job: that job, its first
// unsettled, is the one charged.
auto tDie = test("Scheduler/aDeathBetweenJobsCostsTheNextJob") = []
{
    const auto plugin = fakePlugin(caseFolder("die"));
    const auto outcome = runJobs(settingsFor(RunMode::perPlugin),
                                 jobsFor(plugin, {"pass 1", "die 2", "pass 3"}));

    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.statusOf("die 2") == "error");
    check(contains(outcome.messagesOf("die 2"), "exited with code 3"),
          outcome.messagesOf("die 2"));
    check(outcome.statusOf("pass 3") == "passed");
    check(outcome.launched == 2);
};

// Each launch that fails settles one job, so a run with no worker at all
// still finishes, every job an error, and three workers were tried.
auto tNotLaunched = test("Scheduler/aWorkerThatCannotLaunchStillSettlesEveryJob") = []
{
    const auto folder = caseFolder("not-launched");
    auto settings = settingsFor(RunMode::perPlugin);
    settings.executable = (folder / "no-such-worker").string();

    const auto outcome =
        runJobs(settings, jobsFor(fakePlugin(folder), {"pass 1", "pass 2", "pass 3"}));

    check(outcome.results.size() == 3);
    check(outcome.launched == 3);

    for (const auto& reported: outcome.results)
    {
        check(reported.result.status == Validator::Status::error);
        // POSIX forks first, so the failed exec reads as an exit with 127.
        const auto& message = reported.result.messages.back();
        check(contains(message, "could not be launched")
                  || contains(message, "exited with code 127"),
              message);
    }

    check(outcome.warnings.empty(), outcome.allWarnings());
};

auto tTimeout = test("Scheduler/aHangIsStoppedAtItsTimeout") = []
{
    const auto folder = caseFolder("timeout");
    auto settings = settingsFor(RunMode::perPlugin);
    settings.timeoutMs = 300;

    const auto outcome = runJobs(
        settings, jobsFor(fakePlugin(folder), {"pass 1", "hang 2", "pass 3"}));

    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.statusOf("hang 2") == "error");
    check(contains(outcome.messagesOf("hang 2"), "timed out"),
          outcome.messagesOf("hang 2"));
    check(contains(outcome.messagesOf("hang 2"), "300 ms"));
    check(outcome.statusOf("pass 3") == "passed");
    check(outcome.launched == 2);
    check(outcome.elapsedMs < 10000);

    // No stop grace: killed, never asked.
    check(!markerWritten(folder));
};

// The watchdog times from each test's start, not the worker's: five tests of
// 150 ms in one worker outlast a 600 ms timeout together, and none is killed.
auto tWatchdog = test("Scheduler/theWatchdogTimesEachTestNotTheWorker") = []
{
    auto settings = settingsFor(RunMode::perPlugin);
    settings.timeoutMs = 600;

    const auto outcome = runJobs(
        settings,
        jobsFor(fakePlugin(caseFolder("watchdog")),
                {"slow:150 a", "slow:150 b", "slow:150 c", "slow:150 d", "slow:150 e"}));

    check(outcome.results.size() == 5);

    for (const auto& reported: outcome.results)
        check(reported.result.status == Validator::Status::passed,
              reported.result.test);

    check(outcome.launched == 1);
};

auto tProgress = test("Scheduler/theWatchdogTimesFromATestsLastProgress") = []
{
    auto settings = settingsFor(RunMode::perTest);
    settings.timeoutMs = 300;

    const auto outcome =
        runJobs(settings,
                jobsFor(fakePlugin(caseFolder("progress")), {"busy:1200", "hang"}));

    check(outcome.statusOf("busy:1200") == "passed",
          outcome.messagesOf("busy:1200"));
    check(outcome.statusOf("hang") == "error");
    check(contains(outcome.messagesOf("hang"), "timed out"));
};

// With a stop grace, a worker past its timeout is asked first (SIGTERM) and
// can end on its own; with none it is killed at once.
auto tStopGrace = test("Scheduler/aStopGraceLetsATimedOutWorkerEndCleanly") = []
{
    const auto canAsk = stopRequestsReachWorkers("stop-grace");

    for (auto grace: {2000, 0})
    {
        const auto folder = caseFolder("stop-grace-" + std::to_string(grace));
        auto settings = settingsFor(RunMode::perTest);
        settings.timeoutMs = 300;
        settings.stopGraceMs = grace;

        const auto outcome =
            runJobs(settings, jobsFor(fakePlugin(folder), {"hang"}));

        check(outcome.statusOf("hang") == "error");
        check(contains(outcome.messagesOf("hang"), "timed out"));

        // run() returns only once the pool is idle, so the worker is gone.
        check(markerWritten(folder) == (canAsk && grace > 0),
              "grace " + std::to_string(grace));
        check(outcome.elapsedMs < 10000);
    }
};

// One that ignores the request is killed when the grace runs out.
auto tStubborn = test("Scheduler/aWorkerThatIgnoresTheStopIsKilledAfterTheGrace") = []
{
    const auto canAsk = stopRequestsReachWorkers("stubborn");
    auto settings = settingsFor(RunMode::perTest);
    settings.timeoutMs = 300;
    settings.stopGraceMs = 700;

    const auto outcome =
        runJobs(settings, jobsFor(fakePlugin(caseFolder("stubborn")), {"stubborn"}));

    check(outcome.statusOf("stubborn") == "error");
    check(contains(outcome.messagesOf("stubborn"), "timed out"));
    check(outcome.elapsedMs < 10000);

    // The timeout, then the whole grace.
    if (canAsk)
        check(outcome.elapsedMs >= 900, std::to_string(outcome.elapsedMs));
};

// --fail-fast per plugin: the failure skips the rest, and the worker, already
// in the next job, is stopped with the grace.
auto tFailFastPerPlugin = test("Scheduler/failFastStopsThePluginsWorker") = []
{
    const auto canAsk = stopRequestsReachWorkers("fail-fast-per-plugin");
    const auto folder = caseFolder("fail-fast-per-plugin");
    auto settings = settingsFor(RunMode::perPlugin);
    settings.failFast = true;
    settings.stopGraceMs = 2000;

    const auto outcome = runJobs(
        settings, jobsFor(fakePlugin(folder), {"fail 1", "hang 2", "pass 3"}));

    check(outcome.statusOf("fail 1") == "failed");
    check(outcome.statusOf("hang 2") == "skipped");
    check(contains(outcome.messagesOf("hang 2"), "fail-fast"));
    check(outcome.statusOf("pass 3") == "skipped");
    check(outcome.launched == 1);
    check(outcome.elapsedMs < 10000);
    check(markerWritten(folder) == canAsk);
};

// And per test, one worker at a time: the queued ones are dropped unlaunched.
auto tFailFastPerTest = test("Scheduler/failFastDropsThePluginsQueuedWorkers") = []
{
    const auto folder = caseFolder("fail-fast-per-test");
    auto settings = settingsFor(RunMode::perTest, 1);
    settings.failFast = true;

    const auto other = fakePlugin(folder, "B");
    auto jobs = jobsFor(fakePlugin(folder, "A"), {"fail 1", "pass 2", "pass 3"});
    jobs.add(jobFor(other, "pass other"));

    const auto outcome = runJobs(settings, jobs);

    check(outcome.order("A") == Vector<std::string> {"fail 1", "pass 2", "pass 3"});
    check(outcome.statusOf("pass 2") == "skipped");
    check(outcome.statusOf("pass 3") == "skipped");
    check(outcome.statusOf("pass other") == "passed");
    check(outcome.launched == 2);
};

// A worker that crashes after its last test fails nothing: one warning on its
// plugin, naming that test, per worker.
auto tExitCrash = test("Scheduler/aCrashAtExitIsAWarningNotAFailure") = []
{
    const auto folder = caseFolder("exit-crash");
    const auto plugin = fakePlugin(folder, "exit-crash");

    const auto perTest = runJobs(settingsFor(RunMode::perTest),
                                 jobsFor(plugin, {"pass 1", "pass 2"}));

    check(perTest.statusOf("pass 1") == "passed");
    check(perTest.statusOf("pass 2") == "passed");
    check(perTest.warnings.size() == 2, perTest.allWarnings());

    for (const auto& warning: perTest.warnings)
        check(contains(warning, "crashed") && contains(warning, "at exit"), warning);

    const auto perPlugin = runJobs(settingsFor(RunMode::perPlugin),
                                   jobsFor(plugin, {"pass 1", "pass 2", "pass 3"}));

    check(perPlugin.results.size() == 3);

    for (const auto& reported: perPlugin.results)
        check(reported.result.status == Validator::Status::passed);

    check(perPlugin.launched == 1);
    check(perPlugin.warnings.size() == 1, perPlugin.allWarnings());

    if (perPlugin.warnings.size() == 1)
        check(contains(perPlugin.warnings[0], "after its last test, \"pass 3\""),
              perPlugin.warnings[0]);
};

auto tExitCode = test("Scheduler/aBadExitCodeAfterTheLastTestIsAWarning") = []
{
    const auto outcome =
        runJobs(settingsFor(RunMode::perPlugin),
                jobsFor(fakePlugin(caseFolder("exit-code"), "exit-code"),
                        {"pass 1", "fail 2"}));

    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.statusOf("fail 2") == "failed");
    check(outcome.warnings.size() == 1, outcome.allWarnings());

    if (outcome.warnings.size() == 1)
        check(contains(outcome.warnings[0], "exited with code 5"),
              outcome.warnings[0]);
};

// One that never exits is stopped a timeout after its last test.
auto tExitHang = test("Scheduler/aHangAtExitIsAWarning") = []
{
    auto settings = settingsFor(RunMode::perTest);
    settings.timeoutMs = 300;

    const auto outcome = runJobs(
        settings,
        jobsFor(fakePlugin(caseFolder("exit-hang"), "exit-hang"), {"pass 1"}));

    check(outcome.statusOf("pass 1") == "passed");
    check(outcome.warnings.size() == 1, outcome.allWarnings());

    if (outcome.warnings.size() == 1)
        check(contains(outcome.warnings[0], "did not exit within 300 ms"),
              outcome.warnings[0]);

    check(outcome.elapsedMs < 10000);
};

// In-process jobs run in this process, through the catalogue, with no worker.
auto tInProcess = test("Scheduler/inProcessRunsHereWithoutWorkers") = []
{
    const auto outcome =
        runJobs(settingsFor(RunMode::inProcess),
                jobsFor(fakePlugin(caseFolder("in-process")), {"pass 1"}));

    check(outcome.launched == 0);
    check(outcome.statusOf("pass 1") == "error");
    check(contains(outcome.messagesOf("pass 1"), "no test is named"));
};

// --fail-fast's texts, exactly as before cancel() shared its path: the
// failure's own for what it drops, the short one for what settles later (a
// dying worker's rest, in-process jobs not yet run).
auto tFailFastTexts = test("Scheduler/failFastReasonsAreUnchanged") = []
{
    const auto after = std::string("skipped: --fail-fast, after \"fail 1\" failed");
    auto perPlugin = settingsFor(RunMode::perPlugin);
    perPlugin.failFast = true;

    const auto dropped = runJobs(perPlugin,
                                 jobsFor(fakePlugin(caseFolder("fail-fast-texts")),
                                         {"fail 1", "hang 2", "pass 3"}));

    check(lastMessageOf(dropped, "hang 2") == after,
          lastMessageOf(dropped, "hang 2"));
    check(lastMessageOf(dropped, "pass 3") == after,
          lastMessageOf(dropped, "pass 3"));

    auto perTest = settingsFor(RunMode::perTest, 1);
    perTest.failFast = true;

    const auto queued =
        runJobs(perTest,
                jobsFor(fakePlugin(caseFolder("fail-fast-texts-queued")),
                        {"fail 1", "pass 2"}));

    check(lastMessageOf(queued, "pass 2") == after, lastMessageOf(queued, "pass 2"));

    const auto crashed =
        runJobs(perPlugin,
                jobsFor(fakePlugin(caseFolder("fail-fast-texts-crash")),
                        {"crash 1", "pass 2"}));

    check(crashed.statusOf("crash 1") == "error");
    check(lastMessageOf(crashed, "pass 2") == "skipped: --fail-fast",
          lastMessageOf(crashed, "pass 2"));

    auto inProcess = settingsFor(RunMode::inProcess);
    inProcess.failFast = true;

    const auto here = runJobs(
        inProcess,
        jobsFor(fakePlugin(caseFolder("fail-fast-texts-here")), {"x 1", "x 2"}));

    check(here.statusOf("x 1") == "error");
    check(lastMessageOf(here, "x 2") == "skipped: --fail-fast",
          lastMessageOf(here, "x 2"));
};

// Per test, two workers running (one obeys the stop request, one ignores it)
// and two queued: every job reports skipped at once, the run finishes once the
// stubborn one is killed after the grace, and the killed workers cost no
// error and no warning.
auto tCancelPerTest = test("Scheduler/cancelStopsRunningPerTestWorkers") = []
{
    const auto canAsk = stopRequestsReachWorkers("cancel-per-test");
    const auto folder = caseFolder("cancel-per-test");
    auto settings = settingsFor(RunMode::perTest, 2);
    settings.stopGraceMs = 600;

    auto run = Driven(
        settings,
        jobsFor(fakePlugin(folder), {"hang 1", "stubborn 2", "pass 3", "pass 4"}));

    run.scheduler.start();
    check(run.pollUntil([&] { return run.started.size() == 2; }));
    check(run.outcome.results.empty());

    const auto cancelledAt = std::chrono::steady_clock::now();
    run.scheduler.cancel();

    check(run.scheduler.wasCancelled());
    check(run.outcome.results.size() == 4);
    check(run.allSkippedFor(cancelledReason), lastMessageOf(run.outcome, "hang 1"));

    // The stubborn worker holds the run open for the grace, no longer.
    if (canAsk)
        check(!run.scheduler.isFinished());

    check(run.pollUntilFinished());

    const auto stoppedMs = msSince(cancelledAt);
    check(stoppedMs < 5000, std::to_string(stoppedMs));

    if (canAsk)
        check(stoppedMs >= 500, std::to_string(stoppedMs));

    check(markerWritten(folder) == canAsk);
    check(run.outcome.results.size() == 4);
    check(run.outcome.warnings.empty(), run.outcome.allWarnings());
    check(run.scheduler.workersLaunched() == 2);

    // Idempotent: nothing more reports.
    run.scheduler.cancel("skipped: again");
    run.scheduler.poll();
    check(run.outcome.results.size() == 4);
};

// Per plugin, cancelled from a callback inside poll(): it waits for that
// poll() to return, then settles what each worker had left, and the job a
// worker had already finished keeps its verdict.
auto tCancelPerPlugin =
    test("Scheduler/cancelFromACallbackStopsPerPluginWorkers") = []
{
    const auto canAsk = stopRequestsReachWorkers("cancel-per-plugin");
    const auto folder = caseFolder("cancel-per-plugin");
    auto settings = settingsFor(RunMode::perPlugin, 2);
    settings.stopGraceMs = 2000;

    auto jobs = jobsFor(fakePlugin(folder, "A"), {"pass 1", "hang 2", "pass 3"});
    jobs.add(jobFor(fakePlugin(folder, "B"), "hang b"));

    auto run = Driven(settings, jobs);
    auto resultsInCallback = -1;
    auto cancelledInCallback = true;

    run.onStarted = [&](const std::string&)
    {
        if (!run.started.contains("hang 2") || !run.started.contains("hang b"))
            return;

        run.scheduler.cancel("skipped: stopped by the user");
        resultsInCallback = run.outcome.results.size();
        cancelledInCallback = run.scheduler.wasCancelled();
    };

    run.scheduler.start();
    check(run.pollUntil([&] { return run.scheduler.wasCancelled(); }));

    // Deferred to the end of the poll() the callback came from.
    check(resultsInCallback == 1, std::to_string(resultsInCallback));
    check(!cancelledInCallback);

    check(run.outcome.results.size() == 4);
    check(run.outcome.statusOf("pass 1") == "passed");

    for (const auto* name: {"hang 2", "pass 3", "hang b"})
    {
        check(run.outcome.statusOf(name) == "skipped", name);
        check(lastMessageOf(run.outcome, name) == "skipped: stopped by the user",
              lastMessageOf(run.outcome, name));
    }

    check(run.pollUntilFinished());
    check(markerWritten(folder) == canAsk);
    check(run.outcome.results.size() == 4);
    check(run.outcome.warnings.empty(), run.outcome.allWarnings());
    check(run.scheduler.workersLaunched() == 2);
};

// Before start() every queued job reports skipped and the run is over; start()
// and poll() then do nothing.
auto tCancelBeforeStart = test("Scheduler/cancelBeforeStartSkipsEverything") = []
{
    auto run = Driven(settingsFor(RunMode::perTest),
                      jobsFor(fakePlugin(caseFolder("cancel-before-start")),
                              {"pass 1", "pass 2", "hang 3"}));

    run.scheduler.cancel();

    check(run.scheduler.isFinished());
    check(run.scheduler.wasCancelled());
    check(run.outcome.order() == Vector<std::string> {"pass 1", "pass 2", "hang 3"});
    check(run.allSkippedFor(cancelledReason));

    run.scheduler.start();
    run.scheduler.poll();
    run.scheduler.run();

    check(run.scheduler.workersLaunched() == 0);
    check(run.outcome.results.size() == 3);
};

// Once the run has finished, cancel() is a no-op.
auto tCancelAfterFinish = test("Scheduler/cancelAfterFinishDoesNothing") = []
{
    auto run = Driven(settingsFor(RunMode::perTest),
                      jobsFor(fakePlugin(caseFolder("cancel-after-finish")),
                              {"pass 1", "fail 2"}));

    run.scheduler.run();
    check(run.scheduler.isFinished());

    run.scheduler.cancel();

    check(!run.scheduler.wasCancelled());
    check(run.scheduler.isFinished());
    check(run.outcome.results.size() == 2);
    check(run.outcome.statusOf("pass 1") == "passed");
    check(run.outcome.statusOf("fail 2") == "failed");
};

// An in-process job runs inside poll() (and a real one pumps the event loop,
// where a GUI timer polls again): a nested poll() runs nothing, and a cancel()
// made there waits for the job to report before skipping the rest. The
// catalogue is empty, so each job reports an error, after its `started`.
auto tNestedPoll =
    test("Scheduler/aNestedPollDoesNothingAndCancelWaitsForTheJob") = []
{
    auto run = Driven(
        settingsFor(RunMode::inProcess),
        jobsFor(fakePlugin(caseFolder("nested-poll")), {"x 1", "x 2", "x 3"}));
    auto startedInNested = -1;

    run.onStarted = [&](const std::string& test)
    {
        if (test != "x 1")
            return;

        run.scheduler.poll();
        run.scheduler.poll();
        startedInNested = run.started.size();
        run.scheduler.cancel();
    };

    run.scheduler.start();
    run.scheduler.poll();

    check(startedInNested == 1, std::to_string(startedInNested));
    check(run.started.size() == 1);
    check(run.scheduler.wasCancelled());
    check(run.scheduler.isFinished());
    check(run.outcome.order() == Vector<std::string> {"x 1", "x 2", "x 3"});
    check(run.outcome.statusOf("x 1") == "error");
    check(lastMessageOf(run.outcome, "x 2") == cancelledReason);
    check(lastMessageOf(run.outcome, "x 3") == cancelledReason);
};

} // namespace SchedulerTests
