// The generic worker pool under the scan coordinator: child processes N at a
// time, how each one ended, the watchdog, streamed lines, cancellation and jobs
// queued mid-run, waiting for activity, the line cap and stopping with a grace.
// The children are FakeScanWorker in the modes this suite needs (stream,
// stream-crash, segfault, spawn, env, stamp, flood, stubborn) and the scan
// suites' own.

#include "HostingTestFormats.h"

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <map>
#include <string>
#include <thread>

#ifndef MAKEASOUND_FAKE_SCAN_WORKER
#error "MAKEASOUND_FAKE_SCAN_WORKER must name the FakeScanWorker executable"
#endif

namespace HostingWorkerPoolTests
{
using namespace nano;
using namespace HostingTestFormats;

namespace
{
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::int64_t msSince(Clock::time_point start)
{
    const auto elapsed = Clock::now() - start;

    return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
}

WorkerJob fakeJob(const char* mode, const char* delayMs = nullptr)
{
    auto job = WorkerJob();
    job.executable = MAKEASOUND_FAKE_SCAN_WORKER;
    job.arguments = {"--fake-worker", mode};

    if (delayMs != nullptr)
        job.arguments.add({"--delay", delayMs});

    job.arguments.add("Target.vst3");
    return job;
}

bool contains(const std::string& text, const char* part)
{
    return text.find(part) != std::string::npos;
}

// Polls on this thread, as an app's timer would, until the pool is idle or the
// budget runs out: generous for a loaded machine, bounded so a wedged run fails.
bool pumpUntilIdle(WorkerPool& pool, int budgetMs = 30000)
{
    const auto start = Clock::now();

    while (!pool.isIdle() && msSince(start) < budgetMs)
    {
        pool.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    return pool.isIdle();
}

// Drives the pool as the console tools do: poll, then sleep in
// waitForActivity() with a wait long enough that only a wake ends it in time.
bool waitUntilIdle(WorkerPool& pool, int budgetMs = 30000)
{
    const auto start = Clock::now();

    while (!pool.isIdle() && msSince(start) < budgetMs)
    {
        pool.poll();

        if (!pool.isIdle())
            pool.waitForActivity(5000);
    }

    return pool.isIdle();
}

// Waits and polls until `done` holds or the budget runs out.
template <typename Condition>
bool waitUntil(WorkerPool& pool, Condition done, int budgetMs = 20000)
{
    const auto start = Clock::now();

    while (!done() && msSince(start) < budgetMs)
    {
        pool.waitForActivity(5000);
        pool.poll();
    }

    return done();
}

WorkerJob withArguments(WorkerJob job, const char* name, const char* value)
{
    job.arguments.insert(2, name);
    job.arguments.insert(3, value);
    return job;
}

std::int64_t steadyNs()
{
    const auto now = Clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

struct Recorder
{
    void listenTo(WorkerPool& pool)
    {
        pool.onJobStarted = [this, &pool](WorkerJobId id)
        {
            started.add(id);
            mostAtOnce = std::max(mostAtOnce, pool.runningCount());
        };

        pool.onJobFinished = [this](WorkerJobId id, const WorkerResult& result)
        {
            order.add(id);
            results[id] = result;
        };

        pool.onAllFinished = [this] { ++allFinished; };
    }

    Vector<WorkerJobId> started;
    Vector<WorkerJobId> order;
    std::map<WorkerJobId, WorkerResult> results;
    int mostAtOnce = 0;
    int allFinished = 0;
};

// One job through a fresh pool.
WorkerResult runOne(WorkerJob job, int timeoutMs = 30000)
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);
    pool.setTimeoutMs(timeoutMs);

    const auto id = pool.add(std::move(job));

    check(pumpUntilIdle(pool));
    check(recorder.results.size() == 1);
    check(recorder.allFinished == 1);

    return recorder.results.count(id) == 1 ? recorder.results[id] : WorkerResult();
}
} // namespace

auto tExit = test("HostingWorkerPool/aJobReportsItsExitAndOutput") = []
{
    const auto ok = runOne(fakeJob("ok"));
    check(ok.succeeded());
    check(ok.end == WorkerEnd::exited);
    check(ok.exitCode == 0);
    check(contains(ok.output, "[FakePlugin] loading Target.vst3"));
    check(contains(ok.output, "[FakePlugin] goodbye"));
    check(ok.durationMs >= 0);

    const auto refused = runOne(fakeJob("crash"));
    check(!refused.succeeded());
    check(refused.end == WorkerEnd::exited);
    check(refused.exitCode == 3);
    check(contains(refused.errorOutput, "refusing to scan Target.vst3"));

    auto merged = fakeJob("crash");
    merged.mergeErrorOutput = true;
    const auto both = runOne(std::move(merged));
    check(contains(both.output, "refusing to scan"));
    check(both.errorOutput.empty());

    auto missing = WorkerJob();
    missing.executable =
        (fs::temp_directory_path() / "MakeASoundNoSuchWorker").string();
    const auto unlaunched = runOne(std::move(missing));
    check(unlaunched.end == WorkerEnd::notLaunched
              || (unlaunched.end == WorkerEnd::exited && unlaunched.exitCode != 0),
          "a missing executable neither launches nor succeeds");
};

auto tCrash = test("HostingWorkerPool/aFaultIsACrashNotAnExit") = []
{
    const auto crashed = runOne(fakeJob("segfault"));
    check(crashed.end == WorkerEnd::crashed);
    check(!crashed.succeeded());
    check(crashed.exitCode != 0);

    // Plain exits read as exits on every platform.
    check(classifyWorkerExit(0).end == WorkerEnd::exited);
    check(classifyWorkerExit(3).end == WorkerEnd::exited);
};

auto tTimeout = test("HostingWorkerPool/aHungJobIsKilledAtItsTimeout") = []
{
    const auto start = Clock::now();
    const auto hung = runOne(fakeJob("hang"), 300);
    check(hung.end == WorkerEnd::timedOut);
    check(hung.durationMs >= 300);
    check(msSince(start) < 20000);

    // A job's own timeout wins over a pool with no watchdog.
    auto ownTimeout = fakeJob("hang");
    ownTimeout.timeoutMs = 300;
    const auto own = runOne(std::move(ownTimeout), 0);
    check(own.end == WorkerEnd::timedOut);

    // And a job may opt out of the pool's.
    auto noTimeout = fakeJob("ok", "400");
    noTimeout.timeoutMs = 0;
    check(runOne(std::move(noTimeout), 100).succeeded());
};

auto tDescendants =
    test("HostingWorkerPool/killDescendantsEndsWhatTheJobStarted") = []
{
    // The grandchild shares the job's stdout, so the pool would see end-of-file
    // only when it, too, is gone: a minute, unless the kill reaches it.
    auto job = fakeJob("spawn");
    job.killDescendants = true;

    const auto start = Clock::now();
    const auto result = runOne(std::move(job), 500);

    check(result.end == WorkerEnd::timedOut);
    check(contains(result.output, "spawned"));
    check(msSince(start) < 20000);
};

auto tLimit = test("HostingWorkerPool/thePoolNeverRunsMoreThanTheLimit") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    pool.setMaxConcurrent(2);
    check(pool.maxConcurrent() == 2);

    for (auto i = 0; i < 5; ++i)
        pool.add(fakeJob("ok", "300"));

    check(pool.queuedCount() == 5);
    check(pool.runningCount() == 0);

    const auto start = Clock::now();
    pool.poll();
    check(pool.runningCount() == 2);
    check(pool.queuedCount() == 3);

    check(pumpUntilIdle(pool));
    check(recorder.results.size() == 5);
    check(recorder.mostAtOnce == 2);
    check(recorder.allFinished == 1);

    // Five 300 ms jobs two at a time take at least three rounds.
    check(msSince(start) >= 900);

    for (const auto& entry: recorder.results)
        check(entry.second.succeeded());
};

auto tGroups = test("HostingWorkerPool/aGroupLimitHoldsBackOnlyItsGroup") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    pool.setMaxConcurrent(4);
    pool.setMaxPerGroup(1);

    auto inGroup = [](const char* group)
    {
        auto job = fakeJob("ok", "200");
        job.group = group;
        return job;
    };

    const auto a1 = pool.add(inGroup("A"));
    const auto a2 = pool.add(inGroup("A"));
    const auto b1 = pool.add(inGroup("B"));
    const auto ungrouped = pool.add(inGroup(""));

    pool.poll();
    check(pool.isRunning(a1));
    check(pool.isQueued(a2));
    check(pool.isRunning(b1));
    check(pool.isRunning(ungrouped));

    check(pumpUntilIdle(pool));
    check(recorder.results.size() == 4);
    check(recorder.started.size() == 4 && recorder.started[3] == a2);
};

auto tStream = test("HostingWorkerPool/linesStreamBeforeTheJobEnds") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    auto lines = Vector<std::string>();
    auto job = fakeJob("stream");
    job.arguments.insert(2, "--pause");
    job.arguments.insert(3, "2000");
    job.onOutputLine = [&](std::string_view line) { lines.add(std::string(line)); };

    const auto id = pool.add(std::move(job));
    const auto start = Clock::now();

    while (lines.empty() && msSince(start) < 20000)
    {
        pool.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    // The first line came while the child was still in its pause.
    check(lines.size() == 1 && lines[0] == "first line");
    check(pool.isRunning(id));
    check(recorder.results.empty());

    check(pumpUntilIdle(pool));
    check(lines.size() == 3);
    check(lines.size() == 3 && lines[1] == "second line");
    check(lines.size() == 3 && lines[2] == "unterminated");

    // The whole output is still there, verbatim.
    check(recorder.results[id].succeeded());
    check(contains(recorder.results[id].output, "second line\r\nunterminated"));
};

auto tStreamCrash = test("HostingWorkerPool/aCrashKeepsWhatTheJobWrote") = []
{
    auto lines = Vector<std::string>();
    auto job = fakeJob("stream-crash");
    job.onOutputLine = [&](std::string_view line) { lines.add(std::string(line)); };

    const auto result = runOne(std::move(job));

    check(result.end == WorkerEnd::crashed);
    check(contains(result.output, "before the crash\nhalf"));
    check(lines.size() == 2);
    check(lines.size() == 2 && lines[0] == "before the crash");
    check(lines.size() == 2 && lines[1] == "half");
};

auto tEnvironment = test("HostingWorkerPool/aJobGetsItsEnvironmentAndFolder") = []
{
    const auto folder = fs::temp_directory_path() / "MakeASoundWorkerPoolTests";
    fs::create_directories(folder);

    auto job = fakeJob("env");
    job.environment.add(
        WorkerEnvironmentVariable {"MAKEASOUND_WORKER_TEST", "from the pool"});
    job.workingDirectory = folder.string();

    const auto result = runOne(std::move(job));

    check(result.succeeded());
    check(contains(result.output, "env=from the pool"));
    check(contains(result.output, "MakeASoundWorkerPoolTests"), result.output);
};

auto tCancel = test("HostingWorkerPool/cancelDropsQueuedAndKillsRunningJobs") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    pool.setMaxConcurrent(2);

    const auto first = pool.add(fakeJob("hang"));
    const auto second = pool.add(fakeJob("hang"));
    const auto third = pool.add(fakeJob("hang"));
    const auto fourth = pool.add(fakeJob("hang"));

    pool.poll();
    check(pool.isRunning(first) && pool.isRunning(second));

    const auto start = Clock::now();

    // A running job: killed, and the next queued one takes its place.
    check(pool.cancel(first));
    check(!pool.isRunning(first));
    check(!pool.cancel(first));
    check(!pool.cancel(12345));

    // A queued one: dropped before it starts.
    check(pool.cancel(fourth));
    check(!pool.isQueued(fourth));

    pool.poll();
    check(pool.isRunning(third));
    check(pool.runningCount() == 2);

    pool.cancelAll();
    check(pool.isIdle());
    check(msSince(start) < 10000);

    // A cancelled job reports nothing.
    pool.poll();
    check(recorder.results.empty());
    check(recorder.allFinished == 0);
    check(recorder.started.size() == 3);
};

auto tCancelFromCallback =
    test("HostingWorkerPool/aCallbackMayCancelEverything") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    pool.setMaxConcurrent(1);
    pool.onJobStarted = [&](WorkerJobId id)
    {
        recorder.started.add(id);
        pool.cancelAll();
    };

    pool.add(fakeJob("hang"));
    pool.add(fakeJob("hang"));
    pool.poll();

    check(pool.isIdle());
    check(recorder.started.size() == 1);
    check(recorder.results.empty());
};

auto tQueueWhileRunning = test("HostingWorkerPool/jobsQueuedMidRunRunToo") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    auto first = WorkerJobId(0);
    auto chained = WorkerJobId(0);

    // The first job's finish queues another from inside the callback.
    pool.onJobFinished = [&](WorkerJobId id, const WorkerResult& result)
    {
        recorder.order.add(id);
        recorder.results[id] = result;

        if (id == first)
            chained = pool.add(fakeJob("ok", "100"));
    };

    first = pool.add(fakeJob("ok", "400"));
    pool.poll();

    // And one more from outside while the first runs.
    const auto late = pool.add(fakeJob("ok"));

    check(pumpUntilIdle(pool));
    check(recorder.results.size() == 3);
    check(recorder.results.count(first) == 1);
    check(recorder.results.count(chained) == 1);
    check(recorder.results.count(late) == 1);
    check(recorder.order.size() == 3 && recorder.order[2] == chained);
    check(recorder.allFinished == 1);
};

auto tWaitLine = test("HostingWorkerPool/waitForActivityWakesOnALine") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    // The child stamps its line with the machine's steady clock, so the
    // latency from its write to the line reaching onOutputLine is measured.
    auto stampNs = std::int64_t(0);
    auto seenNs = std::int64_t(0);

    auto job = withArguments(fakeJob("stamp"), "--pause", "300");
    job.onOutputLine = [&](std::string_view line)
    {
        if (line.starts_with("stamp "))
        {
            seenNs = steadyNs();
            stampNs = std::stoll(std::string(line.substr(6)));
        }
    };

    pool.add(std::move(job));
    pool.poll();

    const auto start = Clock::now();
    check(waitUntil(pool, [&] { return seenNs != 0; }));

    const auto latencyMs = (seenNs - stampNs) / 1000000;
    check(latencyMs >= 0 && latencyMs < 50, std::to_string(latencyMs));

    // Never sat out a whole 5 s wait.
    check(msSince(start) < 4000);

    check(waitUntilIdle(pool));
    check(recorder.results.size() == 1);
};

auto tWaitExit = test("HostingWorkerPool/waitForActivityWakesOnAnExit") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    // No onOutputLine, so no line wakes it: only the end of the child.
    const auto id = pool.add(fakeJob("ok", "300"));
    pool.poll();
    check(pool.isRunning(id));

    const auto start = Clock::now();
    check(pool.waitForActivity(5000));
    check(msSince(start) < 3000, std::to_string(msSince(start)));

    pool.poll();
    check(recorder.results.size() == 1);
    check(recorder.results[id].succeeded());
    check(contains(recorder.results[id].output, "[FakePlugin] goodbye"));
    check(pool.isIdle());
};

auto tWaitTimeout = test("HostingWorkerPool/waitForActivityHonoursItsTimeout") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);

    // An idle pool waits out the timeout.
    auto start = Clock::now();
    check(!pool.waitForActivity(100));
    check(msSince(start) >= 95 && msSince(start) < 2000);

    // So does one whose child neither writes nor ends, with no watchdog.
    pool.setTimeoutMs(0);
    const auto hung = pool.add(fakeJob("hang"));

    // A job that can start is work already.
    start = Clock::now();
    check(pool.waitForActivity(5000));
    check(msSince(start) < 100);

    pool.poll();
    check(pool.isRunning(hung));

    start = Clock::now();
    check(!pool.waitForActivity(150));
    check(msSince(start) >= 145 && msSince(start) < 2000);

    // wake() ends a wait, from this thread before it or from another.
    pool.wake();
    start = Clock::now();
    check(pool.waitForActivity(5000));
    check(msSince(start) < 100);

    auto waker = std::thread(
        [&pool]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            pool.wake();
        });

    start = Clock::now();
    check(pool.waitForActivity(5000));
    check(msSince(start) < 2000);
    waker.join();

    // A job's timeout coming due ends the wait, well before the caller's.
    pool.cancelAll();

    auto timed = fakeJob("hang");
    timed.timeoutMs = 300;
    const auto id = pool.add(std::move(timed));
    pool.poll();

    start = Clock::now();
    check(pool.waitForActivity(10000));
    check(msSince(start) >= 250 && msSince(start) < 3000);

    pool.poll();
    check(recorder.results.count(id) == 1);
    check(recorder.results[id].end == WorkerEnd::timedOut);
    check(pool.isIdle());
};

auto tLineCap = test("HostingWorkerPool/aFloodingLineIsCutAtTheCap") = []
{
    auto run = [](const char* size, Vector<std::string>& lines)
    {
        auto pool = WorkerPool();
        auto recorder = Recorder();
        recorder.listenTo(pool);
        pool.setMaxLineBytes(1000);

        auto job = withArguments(fakeJob("flood"), "--size", size);
        job.onOutputLine = [&](std::string_view line)
        { lines.add(std::string(line)); };

        const auto id = pool.add(std::move(job));
        check(waitUntilIdle(pool));

        return recorder.results[id];
    };

    auto lines = Vector<std::string>();
    const auto flooded = run("100000", lines);

    check(flooded.succeeded());
    check(flooded.truncatedLines == 1);
    check(lines.size() == 2);
    const auto cut = std::string(1000, 'x') + std::string(workerTruncatedLineMarker);
    check(lines.size() == 2 && lines[0] == cut);
    check(lines.size() == 2 && lines[1] == "after");

    // The whole output is eacp's capture, and keeps everything.
    check(flooded.output.size() >= 100000);

    // A line within the cap is untouched. The cap counts a "\r" before the
    // newline, which the fake's text-mode stdout adds on Windows.
    auto shortLines = Vector<std::string>();
    const auto fits = run("999", shortLines);

    check(fits.truncatedLines == 0);
    check(shortLines.size() == 2 && shortLines[0] == std::string(999, 'x'));
};

auto tStop = test("HostingWorkerPool/stopAsksThenKillsAfterTheGrace") = []
{
    auto pool = WorkerPool();
    auto recorder = Recorder();
    recorder.listenTo(pool);
    pool.setTimeoutMs(0);

    check(!pool.stop(12345));

    // A child that heeds the request ends long before its grace: on POSIX
    // SIGTERM ends it; Windows cannot send the request, and kills at once.
    pool.setStopGraceMs(10000);
    check(pool.stopGraceMs() == 10000);

    const auto heeds = pool.add(fakeJob("hang"));
    check(!pool.stop(heeds));
    pool.poll();

    auto start = Clock::now();
    check(pool.stop(heeds));
    check(!pool.stop(heeds));
    check(waitUntilIdle(pool));
    check(msSince(start) < 5000);
    check(recorder.results[heeds].stopRequested);
    check(!recorder.results[heeds].succeeded());

    // One that ignores it is killed when the grace runs out.
    pool.setStopGraceMs(300);

    auto ignoring = false;
    auto stubborn = fakeJob("stubborn");
    stubborn.onOutputLine = [&](std::string_view line)
    { ignoring = ignoring || line == "ignoring SIGTERM"; };

    const auto ignores = pool.add(std::move(stubborn));
    pool.poll();
    check(waitUntil(pool, [&] { return ignoring; }));

    start = Clock::now();
    check(pool.stop(ignores));
    check(waitUntilIdle(pool));

    const auto& killed = recorder.results[ignores];
    check(killed.stopRequested);
    check(!killed.succeeded());
    check(killed.signal != SIGTERM);
    check(msSince(start) < 5000);

    // A POSIX kill reads as its signal, and came after the grace.
    if (killed.signal != 0)
        check(msSince(start) >= 250, std::to_string(msSince(start)));

    // With no grace, stop() kills at once, and the job still reports.
    pool.setStopGraceMs(0);
    const auto atOnce = pool.add(fakeJob("hang"));
    pool.poll();

    start = Clock::now();
    check(pool.stop(atOnce));
    check(waitUntilIdle(pool));
    check(msSince(start) < 3000);
    check(recorder.results[atOnce].stopRequested);

    // A timeout with a grace asks first, and still reads as a timeout.
    pool.setTimeoutMs(300);
    pool.setStopGraceMs(5000);

    const auto overdue = pool.add(fakeJob("hang"));
    start = Clock::now();
    check(waitUntilIdle(pool));
    check(recorder.results[overdue].end == WorkerEnd::timedOut);
    check(msSince(start) < 4000);
};

auto tDefaults = test("HostingWorkerPool/theDefaultsAreSane") = []
{
    auto pool = WorkerPool();

    check(pool.isIdle());
    check(pool.maxConcurrent() == defaultWorkerJobCount());
    check(pool.maxPerGroup() == 0);
    check(pool.timeoutMs() == 30000);
    check(pool.stopGraceMs() == 0);
    check(pool.maxLineBytes() == 8 * 1024 * 1024);
    check(defaultWorkerJobCount() >= 1 && defaultWorkerJobCount() <= 8);
    check(defaultScanJobCount() == defaultWorkerJobCount());

    pool.setMaxConcurrent(0);
    check(pool.maxConcurrent() == 1);

    pool.setMaxLineBytes(0);
    check(pool.maxLineBytes() == 1);

    // Polling an empty pool does nothing, and announces nothing.
    auto announced = false;
    pool.onAllFinished = [&] { announced = true; };
    pool.poll();
    check(!announced);
};

} // namespace HostingWorkerPoolTests
