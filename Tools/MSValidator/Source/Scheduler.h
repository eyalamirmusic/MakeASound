#pragma once

#include "ToolOptions.h"

#include <MakeASound/Hosting/Workers/WorkerPool.h>
#include <MakeASound/Validator/Runner.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace MakeASound::MSValidator
{

struct SchedulerSettings
{
    RunMode mode = RunMode::perTest;

    // Workers at once, and of one plugin at once (0: no limit beyond `jobs`).
    int jobs = Hosting::defaultWorkerJobCount();
    int maxPerPlugin = 0;

    // A plugin's first failure or error skips the rest of its tests.
    bool failFast = false;

    // How long one test may run before its worker is killed and the test
    // reported as an error: the test's own deadline (Options::timeoutMs, which
    // the test reports itself when it can) plus `graceMs`, for loading and for
    // the test to get its own verdict out first.
    int timeoutMs = 30000;
    int graceMs = 3000;

    // How long a worker the scheduler gives up on (past its timeout, or the
    // rest of a plugin's jobs dropped by --fail-fast) has to go once asked
    // (SIGTERM) before it is killed; WorkerPool::setStopGraceMs, so the
    // external validators' own timeouts get it too. SIGTERM's default action
    // ends a process at once, so only one that handles it waits at all: a
    // plugin or DigiShell given time to close a port or flush a file. A second
    // is ample for that, and next to a test's timeout plus `graceMs` it keeps
    // the slot of a worker that ignores the request barely longer. Zero kills
    // at once. Windows cannot send the request to a windowless worker, so
    // there the kill is always at once.
    int stopGraceMs = 1000;

    // How long auval and aaxval may run.
    int externalTimeoutMs = 10 * 60 * 1000;

    // The worker: this binary.
    std::string executable;

    // The AAX Validator folder aaxval jobs pass on.
    std::string aaxTools;

    // Steinberg's validator (vst3ValidatorExecutable()), and the run's
    // strictness and verbosity, which choose its -e and -q.
    std::string vst3Validator;
    int strictness = 5;
    bool verbose = false;

    // What the editor tests open editors with in in-process mode; a worker
    // gets its own (runValidateWorkerIfRequested).
    Validator::EditorSupport editors;
};

// What Scheduler::cancel() reports the jobs it settles with, unless given
// another reason.
inline constexpr std::string_view cancelledReason = "skipped: cancelled";

// Runs a validation's jobs over a WorkerPool and reports each result as it
// comes. A plain message-thread object: start() queues everything, and poll()
// (from a loop, or a GUI's timer) moves it on; every callback fires from poll().
//
// Per-test mode gives each job a worker; per-plugin mode gives each plugin one
// worker for all its jobs. Either way a worker streams events
// (WorkerProtocol.h), folded per job with ResultBuilder, so a result is
// reported the moment its `finished` event arrives. When a worker dies, the job
// it had started and not finished (or, having started none, its first) becomes
// an error saying how it died, with the end of its stderr; in per-plugin mode
// the jobs it never got to go on in a new worker. A job that runs past its
// timeout has its worker stopped the same way (asked, then killed after
// SchedulerSettings::stopGraceMs). Each death settles at least one job, so a
// plugin that crashes every test still finishes. A worker that settled every
// job it had and then ends badly (crashes or exits non-zero at exit or while
// unloading the plugin, or hangs there past the timeout) costs no test: it is
// reported through onWarning.
//
// auval jobs run /usr/bin/auval directly, vst3 validator jobs Steinberg's
// validator directly, and aaxval jobs this binary in its aaxval worker mode,
// one at a time (dsh listens on a fixed port); all run beside the plugin tests
// and report as tests named "auval", "vst3 validator" and "aaxval".
//
// In-process mode runs the jobs here, one per poll(), while external jobs
// still run in their processes.
//
// --fail-fast stops one plugin and cancel() the whole run, both through the
// same path; see cancel().
class Scheduler
{
public:
    Scheduler(const Hosting::FormatManager& formats,
              const Validator::Catalogue& catalogue,
              SchedulerSettings settings);
    ~Scheduler();

    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    // Queue work before start(): the run's jobs (planJobs), in the order given,
    // and the external validators for one plugin.
    void addJobs(const Vector<Validator::Job>& jobs);
    void addAuval(const Hosting::PluginDescription& plugin, std::int64_t seed);
    void addAAXVal(const Hosting::PluginDescription& plugin, std::int64_t seed);
    void addVST3Validator(const Hosting::PluginDescription& plugin,
                          std::int64_t seed);

    // Ordering hook, for longest-first scheduling from recorded durations:
    // when set, start() launches the queued workers in descending order of the
    // total this returns for their jobs (a stable sort, so ties keep the plan's
    // order). Unset keeps the plan's order.
    std::function<std::int64_t(const Validator::Job&)> expectedDurationMs;

    // start() on a scheduler already cancelled does nothing.
    void start();

    // Moves the run on. A poll() made from inside another (an in-process job
    // pumps the event loop, and a GUI timer polls from there) returns at once
    // and does nothing.
    void poll();

    bool isFinished() const;

    // Stops the whole run: queued workers are dropped, running ones (the
    // external validators' too) are asked to stop and killed after the stop
    // grace, and the aaxval queue and in-process jobs not yet begun are
    // cleared. Every job not yet reported is reported as skipped, with
    // `reason` as its text; a worker it stops reports nothing more, neither an
    // error nor an exit warning. isFinished() turns true once the stopped
    // workers are gone: the next poll() for a worker that obeys the request,
    // the stop grace at most (and at once on Windows, where workers are always
    // killed). Before start() it reports every queued job and finishes the run
    // at once. Idempotent, and a no-op once the run has finished.
    //
    // Called from inside poll() (from a callback, or from an in-process job
    // that pumps the event loop), it takes effect when that poll() returns:
    // an in-process job already running is left to finish and report.
    void cancel(std::string_view reason = cancelledReason);

    // Whether cancel() has taken effect.
    bool wasCancelled() const;

    // Sleeps until poll() has something to do, at most `capMs`: a worker's
    // line or end, a pool deadline, or a test's timeout coming due. Returns at
    // once before start(), and while in-process jobs or a free aaxval slot
    // mean there is work now. For a caller that drives poll() itself.
    void waitForActivity(int capMs);

    // start(), then poll() until finished, sleeping between polls until a
    // worker writes, ends or comes due (waitForActivity).
    void run();

    // Worker processes launched so far (validation, aaxval and auval), and the
    // most that ran at once.
    int workersLaunched() const;
    int peakWorkers() const;

    // A job's result, the moment it is known.
    std::function<void(const Hosting::PluginDescription&,
                       const Validator::TestResult&)>
        onResult;

    // Every event a job reports as it happens (its log, as it streams).
    std::function<void(const Hosting::PluginDescription&, const Validator::Event&)>
        onEvent;

    // A worker's stdout lines that are not events: what the plugin printed.
    std::function<void(const Hosting::PluginDescription&, std::string_view)>
        onWorkerOutput;

    // Something wrong with a plugin outside its tests, as one line of text
    // (with the end of the worker's stderr): today a worker that had settled
    // every job it was given, then crashed, exited non-zero or hung on its way
    // out. Not a result: every job of that worker has already reported.
    std::function<void(const Hosting::PluginDescription&, const std::string&)>
        onWarning;

private:
    struct Impl;
    OwningPointer<Impl> impl;
};

// The key a plugin's jobs share: one class of one module.
std::string pluginKey(const Hosting::PluginDescription& plugin);

} // namespace MakeASound::MSValidator
