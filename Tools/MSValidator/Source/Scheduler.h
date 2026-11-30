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
};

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
// timeout has its worker killed the same way. Each death settles at least one
// job, so a plugin that crashes every test still finishes.
//
// auval jobs run /usr/bin/auval directly, vst3 validator jobs Steinberg's
// validator directly, and aaxval jobs this binary in its aaxval worker mode,
// one at a time (dsh listens on a fixed port); all run beside the plugin tests
// and report as tests named "auval", "vst3 validator" and "aaxval".
//
// In-process mode runs the jobs here, one per poll(), while external jobs
// still run in their processes.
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

    void start();
    void poll();
    bool isFinished() const;

    // start(), then poll() until finished, sleeping between polls until a
    // worker writes, ends or comes due (WorkerPool::waitForActivity).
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

private:
    struct Impl;
    OwningPointer<Impl> impl;
};

// The key a plugin's jobs share: one class of one module.
std::string pluginKey(const Hosting::PluginDescription& plugin);

} // namespace MakeASound::MSValidator
