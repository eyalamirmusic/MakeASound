#include "Scheduler.h"
#include "External.h"
#include "WorkerProtocol.h"

#include <MakeASound/Hosting/Scan/Scanner.h>

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace MakeASound::MSValidator
{

namespace
{
std::int64_t nowMs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

enum class UnitKind
{
    validate, // our tests, in a worker of ours
    auval, // /usr/bin/auval itself
    aaxval, // our aaxval worker mode
    vst3validator // Steinberg's validator itself
};

std::string_view externalName(UnitKind kind) noexcept
{
    switch (kind)
    {
        case UnitKind::auval:
            return auvalTestName;
        case UnitKind::aaxval:
            return aaxvalTestName;
        case UnitKind::vst3validator:
            return vst3ValidatorTestName;
        case UnitKind::validate:
            break;
    }

    return {};
}

// One worker's worth of work: one job (per test), a plugin's jobs (per
// plugin), or one external validator, as one job naming it.
struct Unit
{
    UnitKind kind = UnitKind::validate;
    Hosting::PluginDescription plugin;
    Vector<Validator::Job> jobs;
};

// A unit in the pool, queued or running, and what its events have said.
struct Worker
{
    Unit unit;
    Vector<Validator::ResultBuilder> builders;
    Vector<int> reported;

    // The job that has started and not finished, or -1.
    int current = -1;

    // The job whose `finished` event came last, or -1.
    int lastFinished = -1;

    // When the worker launched (0 while queued), and when it last moved on: a
    // launch, a test's start or a test's end. The watchdog times from there.
    std::int64_t startedAtMs = 0;
    std::int64_t progressAtMs = 0;

    // The request file when the request was too long to pass inline.
    std::string requestFile;
};

bool isFailure(Validator::Status status) noexcept
{
    return status == Validator::Status::failed || status == Validator::Status::error;
}

Validator::Event eventFor(Validator::EventKind kind, const Validator::Job& job)
{
    auto event = Validator::Event();
    event.kind = kind;
    event.test = job.test;
    event.seed = job.seed;
    event.repeat = job.repeat;
    return event;
}

Validator::Job externalJob(std::string_view test,
                           const Hosting::PluginDescription& plugin,
                           std::int64_t seed)
{
    auto job = Validator::Job();
    job.test = std::string(test);
    job.plugin = plugin;
    job.seed = seed;
    return job;
}

// How a worker's end reads as the reason a test got no verdict.
std::string deathReason(const Hosting::WorkerResult& result,
                        const std::string& executable,
                        int limitMs)
{
    const auto tail = Hosting::stderrTail(result.errorOutput);

    switch (result.end)
    {
        case Hosting::WorkerEnd::notLaunched:
            return "ERROR: the worker could not be launched (" + executable + ")";

        case Hosting::WorkerEnd::timedOut:
            return "ERROR: timed out: no verdict within " + std::to_string(limitMs)
                   + " ms, so the worker was killed" + tail;

        case Hosting::WorkerEnd::crashed:
            if (result.signal != 0)
                return "ERROR: the worker crashed in this test (signal "
                       + std::to_string(result.signal) + ")" + tail;

            return "ERROR: the worker crashed in this test (exit code "
                   + std::to_string(result.exitCode) + ")" + tail;

        case Hosting::WorkerEnd::exited:
            break;
    }

    if (result.exitCode != 0)
        return "ERROR: the worker exited with code "
               + std::to_string(result.exitCode) + " in this test" + tail;

    return "ERROR: the worker ended without finishing this test" + tail;
}

// How a worker that had settled every job reads when it then ended badly: at
// exit, or unloading the plugin, after `lastTest`. Empty when it ended well.
std::string exitWarning(const Hosting::WorkerResult& result,
                        const std::string& lastTest,
                        int limitMs)
{
    const auto after = " after its last test, \"" + lastTest + "\"";
    const auto tail = Hosting::stderrTail(result.errorOutput);

    switch (result.end)
    {
        case Hosting::WorkerEnd::notLaunched:
            return {};

        case Hosting::WorkerEnd::timedOut:
            return "the worker did not exit within " + std::to_string(limitMs)
                   + " ms" + after + ", so it was stopped" + tail;

        case Hosting::WorkerEnd::crashed:
            if (result.signal != 0)
                return "the worker crashed (signal " + std::to_string(result.signal)
                       + ")" + after + ", at exit or unloading the plugin" + tail;

            return "the worker crashed (exit code "
                   + std::to_string(result.exitCode) + ")" + after
                   + ", at exit or unloading the plugin" + tail;

        case Hosting::WorkerEnd::exited:
            break;
    }

    if (result.exitCode != 0)
        return "the worker exited with code " + std::to_string(result.exitCode)
               + after + tail;

    return {};
}
} // namespace

std::string pluginKey(const Hosting::PluginDescription& plugin)
{
    return std::to_string(static_cast<int>(plugin.format)) + "|" + plugin.path + "|"
           + plugin.classId;
}

struct Scheduler::Impl
{
    Impl(Scheduler& ownerToUse,
         const Hosting::FormatManager& formatsToUse,
         const Validator::Catalogue& catalogueToUse,
         SchedulerSettings settingsToUse)
        : owner(ownerToUse)
        , formats(formatsToUse)
        , catalogue(catalogueToUse)
        , settings(std::move(settingsToUse))
    {
        pool.setMaxConcurrent(settings.jobs);
        pool.setMaxPerGroup(settings.maxPerPlugin);

        // The validation workers' watchdog is this class's, per test; the pool's
        // times only the external validators, through their own timeouts.
        pool.setTimeoutMs(0);
        pool.setStopGraceMs(settings.stopGraceMs);

        pool.onJobStarted = [this](Hosting::WorkerJobId id) { workerStarted(id); };
        pool.onJobFinished =
            [this](Hosting::WorkerJobId id, const Hosting::WorkerResult& result)
        { workerFinished(id, result); };
    }

    // Cancels before requestFolder, a member, removes the request files. Kills
    // at once, with no stop grace: a destructor has no poll to wait in.
    ~Impl() { pool.cancelAll(); }

    void addJobs(const Vector<Validator::Job>& jobs)
    {
        for (const auto& job: jobs)
        {
            if (settings.mode == RunMode::perPlugin)
            {
                if (auto* unit = pendingUnitFor(job.plugin))
                {
                    unit->jobs.add(job);
                    continue;
                }
            }

            pending.add(Unit {UnitKind::validate, job.plugin, {job}});
        }
    }

    // The validation unit already queued for `plugin`, or null.
    Unit* pendingUnitFor(const Hosting::PluginDescription& plugin)
    {
        const auto key = pluginKey(plugin);

        for (auto& unit: pending)
            if (unit.kind == UnitKind::validate && pluginKey(unit.plugin) == key)
                return &unit;

        return nullptr;
    }

    void addExternal(UnitKind kind,
                     const Hosting::PluginDescription& plugin,
                     std::int64_t seed)
    {
        pending.add(
            Unit {kind, plugin, {externalJob(externalName(kind), plugin, seed)}});
    }

    void start()
    {
        if (cancelled)
            return;

        started = true;

        if (owner.expectedDurationMs)
        {
            auto expected = [this](const Unit& unit)
            {
                auto total = std::int64_t(0);

                for (const auto& job: unit.jobs)
                    total += owner.expectedDurationMs(job);

                return total;
            };

            std::stable_sort(pending.begin(),
                             pending.end(),
                             [&](const Unit& a, const Unit& b)
                             { return expected(a) > expected(b); });
        }

        for (auto& unit: pending)
        {
            if (unit.kind == UnitKind::aaxval)
                aaxQueue.add(std::move(unit));
            else if (unit.kind == UnitKind::validate
                     && settings.mode == RunMode::inProcess)
                for (const auto& job: unit.jobs)
                    inProcessJobs.add(job);
            else
                launch(std::move(unit));
        }

        pending = Vector<Unit>();
        launchNextAAX();
    }

    // Counts the calls of poll() and cancel() on the stack while it lives.
    struct BusyScope
    {
        explicit BusyScope(int& depthToUse) noexcept
            : depth(depthToUse)
        {
            ++depth;
        }

        ~BusyScope() { --depth; }

        BusyScope(const BusyScope&) = delete;
        BusyScope& operator=(const BusyScope&) = delete;

        int& depth;
    };

    // A nested poll() (an in-process job pumping the event loop, or a
    // callback) does nothing: the outer one is mid-way through the state it
    // would move. A cancel() made meanwhile is applied once the outer returns.
    void poll()
    {
        if (!started || busy > 0)
            return;

        {
            const auto scope = BusyScope(busy);
            pool.poll();
            killOverdue();
            launchNextAAX();
            runNextInProcess();
        }

        if (deferredCancel.has_value())
        {
            const auto reason = std::move(*deferredCancel);
            deferredCancel.reset();
            cancel(reason);
        }
    }

    // Ends the run, all of it, through the path --fail-fast stops a plugin
    // by, except that running per-test workers are stopped too.
    void cancel(std::string_view reasonToUse)
    {
        if (cancelled || isFinished())
            return;

        // Inside poll(), the state is mid-change: a callback's caller still
        // holds a worker, or an in-process job is running. Left to poll().
        if (busy > 0)
        {
            if (!deferredCancel.has_value())
                deferredCancel = std::string(reasonToUse);

            return;
        }

        const auto scope = BusyScope(busy);
        const auto reason = std::string(reasonToUse);
        cancelled = true;

        if (!started)
        {
            started = true;
            auto units = std::move(pending);
            pending = Vector<Unit>();

            for (auto& unit: units)
                skipUnit(std::move(unit), reason);

            return;
        }

        auto toEnd = Vector<Hosting::WorkerJobId>();

        for (const auto& entry: workers)
            toEnd.add(entry.first);

        endWorkers(toEnd, reason);
        skipQueuedAAX([](const Unit&) { return true; }, reason);

        while (nextInProcess < inProcessJobs.size())
            skipJob(inProcessJobs[nextInProcess++], reason);
    }

    // Sleeps until poll() has something to do, at most `capMs`: a worker's
    // line or end, a pool deadline, or a validation worker's watchdog (the
    // limit killOverdue() applies) coming due. In-process jobs and a free
    // aaxval slot are work now.
    void waitForActivity(int capMs)
    {
        if (!started || nextInProcess < inProcessJobs.size()
            || (!aaxRunning && !aaxQueue.empty()))
            return;

        const auto limit = settings.timeoutMs + settings.graceMs;
        const auto now = nowMs();
        auto waitMs = static_cast<std::int64_t>(capMs);

        for (const auto& [id, worker]: workers)
            if (worker.unit.kind == UnitKind::validate && worker.startedAtMs != 0)
                waitMs = std::min(waitMs, worker.progressAtMs + limit + 1 - now);

        pool.waitForActivity(static_cast<int>(std::max<std::int64_t>(waitMs, 0)));
    }

    bool isFinished() const
    {
        return started && pool.isIdle() && workers.empty() && aaxQueue.empty()
               && !aaxRunning && nextInProcess >= inProcessJobs.size();
    }

    // Queues a unit's worker in the pool.
    void launch(Unit unit)
    {
        auto worker = Worker();
        worker.unit = std::move(unit);
        worker.builders.resize(worker.unit.jobs.size());
        worker.reported.resize(worker.unit.jobs.size());

        auto job = workerJobFor(worker);
        auto heldId = std::make_shared<Hosting::WorkerJobId>(0);

        // Lines arrive only from poll(), after add() has returned the id.
        job.onOutputLine = [this, heldId](std::string_view line)
        { workerLine(*heldId, line); };

        const auto id = pool.add(std::move(job));
        *heldId = id;
        workers[id] = std::move(worker);
    }

    Hosting::WorkerJob workerJobFor(Worker& worker)
    {
        const auto& unit = worker.unit;
        auto job = Hosting::WorkerJob();

        switch (unit.kind)
        {
            case UnitKind::auval:
                job = auvalJob(unit.plugin, settings.externalTimeoutMs)
                          .value_or(Hosting::WorkerJob());
                break;

            case UnitKind::vst3validator:
                job = vst3ValidatorJob(unit.plugin,
                                       settings.vst3Validator,
                                       settings.strictness,
                                       settings.verbose,
                                       settings.externalTimeoutMs)
                          .value_or(Hosting::WorkerJob());
                break;

            case UnitKind::aaxval:
                job.executable = settings.executable;
                job.arguments = {std::string(aaxvalArgument),
                                 unit.plugin.path,
                                 "--aax-tools",
                                 settings.aaxTools};
                job.timeoutMs = settings.externalTimeoutMs;
                break;

            case UnitKind::validate:
                job.executable = settings.executable;
                job.arguments = {std::string(validateArgument),
                                 requestArgument(worker)};
                break;
        }

        job.group = pluginKey(unit.plugin);
        job.killDescendants = true;
        return job;
    }

    std::string requestArgument(Worker& worker)
    {
        const auto request = WorkerRequest {worker.unit.jobs};
        auto encoded = encodeRequest(request);

        if (encoded.size() <= longestInlineRequest)
            return encoded;

        if (!requestFolder.has_value())
        {
            requestFolder.emplace("-MSValidator");
            eacp::Files::createDirectories(requestFolder->path());
        }

        const auto path = requestFolder->path()
                          / ("request-" + std::to_string(++requestCount) + ".json");

        eacp::Files::writeFile(path, requestJson(request));
        worker.requestFile = path.str();
        return "@" + worker.requestFile;
    }

    void workerStarted(Hosting::WorkerJobId id)
    {
        const auto found = workers.find(id);

        if (found == workers.end())
            return;

        ++launchedCount;
        peakCount = std::max(peakCount, pool.runningCount());
        found->second.startedAtMs = nowMs();
        found->second.progressAtMs = found->second.startedAtMs;
    }

    void workerLine(Hosting::WorkerJobId id, std::string_view line)
    {
        const auto found = workers.find(id);

        if (found == workers.end())
            return;

        auto& worker = found->second;
        const auto plugin = worker.unit.plugin;
        auto event = std::optional<Validator::Event>();

        if (worker.unit.kind != UnitKind::auval
            && worker.unit.kind != UnitKind::vst3validator)
            event = decodeEventLine(line);

        if (!event.has_value())
        {
            if (owner.onWorkerOutput && !line.empty())
                owner.onWorkerOutput(plugin, line);

            return;
        }

        const auto index = jobIndexFor(worker, *event);

        if (index < 0)
            return;

        if (event->kind == Validator::EventKind::started)
        {
            worker.current = index;
            worker.progressAtMs = nowMs();
        }

        worker.builders[index].add(*event);

        if (owner.onEvent)
            owner.onEvent(plugin, *event);

        if (event->kind == Validator::EventKind::finished)
        {
            // Settling may cancel this worker (--fail-fast), so nothing of it
            // is touched after.
            worker.progressAtMs = nowMs();
            worker.lastFinished = index;
            settle(worker, index);
        }
    }

    // The job of `worker` an event is about: same test and repeat, not settled.
    static int jobIndexFor(const Worker& worker, const Validator::Event& event)
    {
        for (auto i = 0; i < worker.unit.jobs.size(); ++i)
        {
            const auto& job = worker.unit.jobs[i];

            if (worker.reported[i] == 0 && job.test == event.test
                && job.repeat == event.repeat)
                return i;
        }

        return -1;
    }

    // Reports a job whose builder has finished, and applies --fail-fast.
    void settle(Worker& worker, int index)
    {
        worker.reported[index] = 1;

        if (worker.current == index)
            worker.current = -1;

        const auto plugin = worker.unit.plugin;
        const auto result = worker.builders[index].result();

        report(plugin, result);

        if (settings.failFast && isFailure(result.status))
            failFast(plugin, result.test);
    }

    void report(const Hosting::PluginDescription& plugin,
                const Validator::TestResult& result)
    {
        if (owner.onResult)
            owner.onResult(plugin, result);
    }

    // Settles every job of `worker` not yet settled as skipped for `reason`.
    void skipRemaining(Worker& worker, const std::string& reason)
    {
        for (auto i = 0; i < worker.unit.jobs.size(); ++i)
        {
            if (worker.reported[i] != 0)
                continue;

            const auto& job = worker.unit.jobs[i];
            auto& builder = worker.builders[i];

            if (worker.current != i)
                builder.add(eventFor(Validator::EventKind::started, job));

            auto skipped = eventFor(Validator::EventKind::finished, job);
            skipped.status = Validator::Status::skipped;
            skipped.text = reason;
            builder.add(skipped);

            worker.reported[i] = 1;
            report(worker.unit.plugin, builder.result());
        }

        worker.current = -1;
    }

    // Settles every job of a unit that never got a worker as skipped.
    void skipUnit(Unit unit, const std::string& reason)
    {
        auto worker = Worker();
        worker.unit = std::move(unit);
        worker.builders.resize(worker.unit.jobs.size());
        worker.reported.resize(worker.unit.jobs.size());
        skipRemaining(worker, reason);
    }

    // Settles one job that never began as skipped.
    void skipJob(const Validator::Job& job, const std::string& reason)
    {
        skipUnit(Unit {UnitKind::validate, job.plugin, {job}}, reason);
    }

    // Takes the workers `ids` names, ends their pool jobs (endWorker) and
    // settles what each had left as skipped for `reason`. Their lines and ends
    // then reach no one: no error and no exit warning.
    void endWorkers(const Vector<Hosting::WorkerJobId>& ids,
                    const std::string& reason)
    {
        for (auto id: ids)
        {
            if (workers.find(id) == workers.end())
                continue;

            auto worker = takeWorker(id);
            endWorker(id, worker.unit.kind);
            skipRemaining(worker, reason);

            if (worker.unit.kind == UnitKind::aaxval)
                aaxRunning = false;
        }
    }

    // Removes the queued aaxval units `matches` picks, settling them as
    // skipped for `reason`.
    template <typename Matches>
    void skipQueuedAAX(const Matches& matches, const std::string& reason)
    {
        for (auto i = 0; i < aaxQueue.size();)
        {
            if (!matches(aaxQueue[i]))
            {
                ++i;
                continue;
            }

            auto unit = std::move(aaxQueue[i]);
            aaxQueue.erase(aaxQueue.begin() + i);
            skipUnit(std::move(unit), reason);
        }
    }

    // --fail-fast: the plugin's queued workers are dropped and their jobs
    // skipped for `reason`, and so is what a per-plugin worker had left. A
    // per-test worker already running is left to finish. Jobs of the plugin
    // settled later (what a dying worker had left, in-process jobs not yet
    // run) are skipped for `laterReason`.
    void stopPlugin(const Hosting::PluginDescription& plugin,
                    const std::string& reason,
                    const std::string& laterReason)
    {
        const auto key = pluginKey(plugin);

        if (!stopped.emplace(key, laterReason).second)
            return;

        auto toEnd = Vector<Hosting::WorkerJobId>();

        for (const auto& [id, worker]: workers)
            if (pluginKey(worker.unit.plugin) == key
                && (pool.isQueued(id) || worker.unit.jobs.size() > 1))
                toEnd.add(id);

        endWorkers(toEnd, reason);
        skipQueuedAAX([&key](const Unit& unit)
                      { return pluginKey(unit.plugin) == key; },
                      reason);
    }

    void failFast(const Hosting::PluginDescription& plugin, const std::string& test)
    {
        stopPlugin(plugin,
                   "skipped: --fail-fast, after \"" + test + "\" failed",
                   "skipped: --fail-fast");
    }

    // Ends the pool job of a worker already taken (takeWorker), whose lines
    // and end then reach no one. A queued one is dropped. A running one is
    // asked to stop and killed after the stop grace (WorkerPool::stop), so its
    // slot stays taken until it goes. An aaxval worker is killed and waited
    // for at once, so the next one never meets its DigiShell on the fixed port.
    void endWorker(Hosting::WorkerJobId id, UnitKind kind)
    {
        if (kind == UnitKind::aaxval || !pool.isRunning(id))
            pool.cancel(id);
        else
            pool.stop(id);
    }

    // Removes a worker's record, and its request file.
    Worker takeWorker(Hosting::WorkerJobId id)
    {
        auto found = workers.find(id);
        auto worker = std::move(found->second);
        workers.erase(found);

        if (!worker.requestFile.empty())
            eacp::Files::removeFile(eacp::FilePath(worker.requestFile));

        return worker;
    }

    void workerFinished(Hosting::WorkerJobId id, const Hosting::WorkerResult& result)
    {
        if (workers.find(id) == workers.end())
            return;

        auto worker = takeWorker(id);

        switch (worker.unit.kind)
        {
            case UnitKind::auval:
                report(worker.unit.plugin,
                       judgeAuval(result,
                                  worker.unit.jobs[0].seed,
                                  settings.externalTimeoutMs));
                return;

            case UnitKind::vst3validator:
                report(worker.unit.plugin,
                       judgeVST3Validator(result,
                                          worker.unit.jobs[0].seed,
                                          settings.externalTimeoutMs));
                return;

            case UnitKind::aaxval:
                aaxRunning = false;
                settleDeadWorker(worker, result, settings.externalTimeoutMs);
                return;

            case UnitKind::validate:
                settleDeadWorker(
                    worker, result, settings.timeoutMs + settings.graceMs);
                return;
        }
    }

    // A worker ended (or was killed) with jobs unsettled: the one it was in, or
    // its first, is an error saying how it died; in per-plugin mode the rest go
    // on in a new worker. One that had settled them all and still ended badly
    // is a warning on its plugin.
    void settleDeadWorker(Worker& worker,
                          const Hosting::WorkerResult& result,
                          int limitMs)
    {
        auto unsettled = Vector<int>();

        for (auto i = 0; i < worker.unit.jobs.size(); ++i)
            if (worker.reported[i] == 0)
                unsettled.add(i);

        if (unsettled.empty())
        {
            warnOfExit(worker, result, limitMs);
            return;
        }

        const auto inTest =
            worker.current >= 0 && worker.reported[worker.current] == 0;
        const auto culprit = inTest ? worker.current : unsettled[0];
        auto& builder = worker.builders[culprit];

        if (!inTest)
            builder.add(
                eventFor(Validator::EventKind::started, worker.unit.jobs[culprit]));

        const auto since = worker.progressAtMs != 0 ? worker.progressAtMs : nowMs();
        builder.finishAsError(deathReason(result, settings.executable, limitMs),
                              nowMs() - since);
        worker.current = culprit;
        settle(worker, culprit);

        const auto stop = stopped.find(pluginKey(worker.unit.plugin));

        if (stop != stopped.end())
        {
            skipRemaining(worker, stop->second);
            return;
        }

        auto rest = Unit {worker.unit.kind, worker.unit.plugin, {}};

        for (auto i = 0; i < worker.unit.jobs.size(); ++i)
            if (worker.reported[i] == 0)
                rest.jobs.add(worker.unit.jobs[i]);

        if (!rest.jobs.empty())
            launch(std::move(rest));
    }

    void warnOfExit(const Worker& worker,
                    const Hosting::WorkerResult& result,
                    int limitMs)
    {
        const auto last = worker.lastFinished >= 0 ? worker.lastFinished
                                                   : worker.unit.jobs.size() - 1;
        const auto warning =
            exitWarning(result, worker.unit.jobs[last].test, limitMs);

        if (!warning.empty() && owner.onWarning)
            owner.onWarning(worker.unit.plugin, warning);
    }

    // Stops a validation worker whose current test has outlived its timeout
    // (or that has not exited that long after its last), and settles it as a
    // worker that timed out.
    void killOverdue()
    {
        const auto limit = settings.timeoutMs + settings.graceMs;
        const auto now = nowMs();
        auto overdue = Vector<Hosting::WorkerJobId>();

        for (const auto& [id, worker]: workers)
            if (worker.unit.kind == UnitKind::validate && worker.startedAtMs != 0
                && now - worker.progressAtMs > limit && pool.isRunning(id))
                overdue.add(id);

        for (auto id: overdue)
        {
            if (workers.find(id) == workers.end())
                continue;

            auto worker = takeWorker(id);
            endWorker(id, worker.unit.kind);

            auto result = Hosting::WorkerResult();
            result.end = Hosting::WorkerEnd::timedOut;
            settleDeadWorker(worker, result, limit);
        }
    }

    // One aaxval at a time: DigiShell listens on a fixed port.
    void launchNextAAX()
    {
        if (!started || aaxRunning || aaxQueue.empty())
            return;

        auto unit = std::move(aaxQueue[0]);
        aaxQueue.erase(aaxQueue.begin());
        aaxRunning = true;
        launch(std::move(unit));
    }

    // In-process mode: one job per poll, on this thread.
    void runNextInProcess()
    {
        if (nextInProcess >= inProcessJobs.size())
            return;

        const auto job = inProcessJobs[nextInProcess++];
        const auto stop = stopped.find(pluginKey(job.plugin));

        if (stop != stopped.end())
        {
            skipJob(job, stop->second);
            return;
        }

        const auto sink = [this, &job](const Validator::Event& event)
        {
            if (owner.onEvent)
                owner.onEvent(job.plugin, event);
        };

        const auto result = Validator::runJob(job,
                                              catalogue,
                                              formats,
                                              sink,
                                              {.name = Validator::validatorHostName},
                                              settings.editors);
        report(job.plugin, result);

        if (settings.failFast && isFailure(result.status))
            failFast(job.plugin, result.test);
    }

    Scheduler& owner;
    const Hosting::FormatManager& formats;
    const Validator::Catalogue& catalogue;
    SchedulerSettings settings;

    Hosting::WorkerPool pool;
    bool started = false;
    int launchedCount = 0;
    int peakCount = 0;

    Vector<Unit> pending;
    std::map<Hosting::WorkerJobId, Worker> workers;

    // The plugins --fail-fast stopped, by key, and the reason their jobs
    // settled later are skipped for.
    std::map<std::string, std::string> stopped;

    // poll() and cancel() calls on the stack; a cancel() made inside one waits
    // here for poll() to apply it.
    int busy = 0;
    bool cancelled = false;
    std::optional<std::string> deferredCancel;

    Vector<Unit> aaxQueue;
    bool aaxRunning = false;

    Vector<Validator::Job> inProcessJobs;
    int nextInProcess = 0;

    // Created by the first request too long for a command line.
    std::optional<eacp::TemporaryFile> requestFolder;
    int requestCount = 0;
};

Scheduler::Scheduler(const Hosting::FormatManager& formats,
                     const Validator::Catalogue& catalogue,
                     SchedulerSettings settings)
    : impl(EA::makeOwned<Impl>(*this, formats, catalogue, std::move(settings)))
{
}

Scheduler::~Scheduler() = default;

void Scheduler::addJobs(const Vector<Validator::Job>& jobs)
{
    impl->addJobs(jobs);
}

void Scheduler::addAuval(const Hosting::PluginDescription& plugin, std::int64_t seed)
{
    if (auvalJob(plugin, impl->settings.externalTimeoutMs).has_value())
        impl->addExternal(UnitKind::auval, plugin, seed);
}

void Scheduler::addAAXVal(const Hosting::PluginDescription& plugin,
                          std::int64_t seed)
{
    impl->addExternal(UnitKind::aaxval, plugin, seed);
}

void Scheduler::addVST3Validator(const Hosting::PluginDescription& plugin,
                                 std::int64_t seed)
{
    const auto& settings = impl->settings;

    if (vst3ValidatorJob(plugin,
                         settings.vst3Validator,
                         settings.strictness,
                         settings.verbose,
                         settings.externalTimeoutMs)
            .has_value())
        impl->addExternal(UnitKind::vst3validator, plugin, seed);
}

void Scheduler::start()
{
    impl->start();
}

void Scheduler::poll()
{
    impl->poll();
}

bool Scheduler::isFinished() const
{
    return impl->isFinished();
}

void Scheduler::cancel(std::string_view reason)
{
    impl->cancel(reason);
}

bool Scheduler::wasCancelled() const
{
    return impl->cancelled;
}

void Scheduler::waitForActivity(int capMs)
{
    impl->waitForActivity(capMs);
}

void Scheduler::run()
{
    start();

    while (!isFinished())
    {
        poll();

        // Until a worker speaks, ends or comes due; the bound only caps a
        // missed wake.
        if (!isFinished())
            impl->waitForActivity(1000);
    }
}

int Scheduler::workersLaunched() const
{
    return impl->launchedCount;
}

int Scheduler::peakWorkers() const
{
    return impl->peakCount;
}

} // namespace MakeASound::MSValidator
