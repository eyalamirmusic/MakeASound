#include "ScanCoordinator.h"
#include "Scanner.h"
#include "../Workers/WorkerPool.h"

#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/Timer.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <optional>

namespace MakeASound::Hosting
{

int defaultScanJobCount()
{
    return defaultWorkerJobCount();
}

// Subprocess runs go through a WorkerPool, which owns the children, the limit
// and the watchdog; this class turns each WorkerResult into a ModuleScan. An
// in-process run has no children, so it keeps its own small pool of threads.
struct ScanCoordinator::Impl
{
    // What an in-process scan hands back to poll(). Shared with the thread, so a
    // job can move inside the job list while its thread runs.
    struct InProcessState
    {
        std::atomic<bool> finished {false};
        ModuleScan result;
    };

    // One target being scanned on a thread of this process.
    struct InProcessJob
    {
        std::string target;
        std::shared_ptr<InProcessState> state;
        std::shared_ptr<eacp::Threads::Thread> thread;
    };

    Impl(ScanCoordinator& ownerToUse, const FormatManager& formatsToUse)
        : owner(ownerToUse)
        , formats(formatsToUse)
    {
        pool.setMaxConcurrent(maxConcurrent);
        pool.setTimeoutMs(timeout);

        pool.onJobStarted = [this](WorkerJobId id) { workerStarted(id); };
        pool.onJobFinished = [this](WorkerJobId id, const WorkerResult& result)
        { workerFinished(id, result); };
    }

    ~Impl() { stopJobs(); }

    void start(const Vector<std::string>& targets)
    {
        stopRun();

        pending = targets;
        nextPending = 0;
        completedCount = 0;
        totalCount = targets.size();
        runMode = mode;
        running = true;

        if (autoPoll)
            timer = EA::makeOwned<eacp::Threads::Timer>(
                [this] { poll(); }, eacp::Time::MS {pollIntervalMs});

        if (owner.onProgress)
            owner.onProgress(0, totalCount);

        if (!running)
            return;

        if (runMode == ScanMode::Subprocess)
        {
            for (const auto& target: pending)
                workerTargets[pool.add(jobFor(target))] = target;

            pending = Vector<std::string>();
        }

        // The first batch starts now rather than on the first tick.
        poll();
    }

    void cancel()
    {
        if (!running)
            return;

        stopRun();

        if (owner.onFinished)
            owner.onFinished();
    }

    void poll()
    {
        if (!running)
            return;

        if (runMode == ScanMode::Subprocess)
            pool.poll();
        else
            pollInProcess();

        // The callbacks run the caller's code, which may cancel or restart.
        if (!running)
            return;

        if (isIdle())
            finish();
    }

    bool waitForActivity(int waitMs)
    {
        if (!running)
            return false;

        if (runMode == ScanMode::InProcess && inProcessHasWorkNow())
            return true;

        // In-process scans wake the pool's wait when they finish.
        return pool.waitForActivity(waitMs);
    }

    // A thread finished, or a target can start.
    bool inProcessHasWorkNow() const
    {
        if (inProcessJobs.size() < maxConcurrent && nextPending < pending.size())
            return true;

        for (const auto& job: inProcessJobs)
            if (job.state->finished.load(std::memory_order_acquire))
                return true;

        return false;
    }

    bool isIdle() const
    {
        return pool.isIdle() && inProcessJobs.empty()
               && nextPending >= pending.size();
    }

    void report(const ModuleScan& scan)
    {
        ++completedCount;

        if (owner.onModuleScanned)
            owner.onModuleScanned(scan);

        if (running && owner.onProgress)
            owner.onProgress(completedCount, totalCount);
    }

    void finish()
    {
        running = false;
        timer = nullptr;

        if (owner.onFinished)
            owner.onFinished();
    }

    // Ends the run without announcing it: shared by cancel(), which announces it
    // itself, and by a start() that supersedes a run.
    void stopRun()
    {
        running = false;
        timer = nullptr;
        pending = Vector<std::string>();
        nextPending = 0;
        stopJobs();
    }

    void stopJobs()
    {
        pool.cancelAll();
        workerTargets.clear();

        for (auto& job: inProcessJobs)
        {
            // An in-process scan is inside plugin code with no way in.
            if (job.thread != nullptr && job.thread->isJoinable())
                job.thread->join();
        }

        inProcessJobs = Vector<InProcessJob>();
    }

    Vector<std::string> inFlightTargets() const
    {
        auto targets = Vector<std::string>();

        for (auto id: pool.runningJobs())
        {
            const auto found = workerTargets.find(id);

            if (found != workerTargets.end())
                targets.add(found->second);
        }

        for (const auto& job: inProcessJobs)
            targets.add(job.target);

        return targets;
    }

    // Subprocess mode: `executable argumentPrefix... target`.
    WorkerJob jobFor(const std::string& target) const
    {
        auto job = WorkerJob();
        job.executable = command.executable;
        job.arguments = command.argumentPrefix;
        job.arguments.add(target);

        return job;
    }

    void workerStarted(WorkerJobId id)
    {
        const auto found = workerTargets.find(id);

        if (found == workerTargets.end())
            return;

        // A copy: the caller may cancel or restart from inside.
        const auto target = found->second;

        if (owner.onTargetStarted)
            owner.onTargetStarted(target);
    }

    void workerFinished(WorkerJobId id, const WorkerResult& result)
    {
        const auto found = workerTargets.find(id);

        if (found == workerTargets.end())
            return;

        const auto target = found->second;
        workerTargets.erase(found);

        report(scanFrom(target, result));
    }

    // Every way a worker ends is a ModuleScan: a decoded answer, or a crash.
    ModuleScan scanFrom(const std::string& target, const WorkerResult& result) const
    {
        if (result.end == WorkerEnd::notLaunched)
            return crashedHere(target,
                               "the scan worker could not be launched ("
                                   + command.executable + ")");

        if (result.end == WorkerEnd::timedOut)
            return crashedHere(target,
                               "the scan worker was killed after "
                                   + std::to_string(timeout) + " ms");

        const auto errors = stderrTail(result.errorOutput);

        if (result.exitCode != 0)
            return crashedHere(target,
                               "the scan worker exited with code "
                                   + std::to_string(result.exitCode) + errors);

        if (!command.decode)
            return crashedHere(target, "the worker command has no decoder");

        auto decoded = command.decode(result.output);

        if (!decoded.has_value())
            return crashedHere(target,
                               "the scan worker produced no usable result" + errors);

        // The target as the host spelled it is what the cache keys on.
        decoded->path = target;
        return *decoded;
    }

    void pollInProcess()
    {
        for (auto i = 0; i < inProcessJobs.size();)
        {
            auto& job = inProcessJobs[i];

            if (!job.state->finished.load(std::memory_order_acquire))
            {
                ++i;
                continue;
            }

            job.thread->join();
            const auto scan = job.state->result;
            inProcessJobs.erase(inProcessJobs.begin() + i);
            report(scan);

            // report() runs the caller's code, which may cancel or restart.
            if (!running)
                return;
        }

        while (running && inProcessJobs.size() < maxConcurrent
               && nextPending < pending.size())
        {
            auto target = pending[nextPending++];
            startInProcess(target);

            // Last: the caller may cancel or restart from inside.
            if (owner.onTargetStarted)
                owner.onTargetStarted(target);
        }
    }

    void startInProcess(const std::string& target)
    {
        auto state = std::make_shared<InProcessState>();
        auto& job = inProcessJobs.create();

        job.target = target;
        job.state = state;
        job.thread = std::make_shared<eacp::Threads::Thread>(
            [this, state, target]
            {
                try
                {
                    auto outcome = formats.scanTarget(target);

                    // A request that cannot be acted on is still an answer about
                    // the target: a clean failure, not a crash.
                    if (outcome.request != TargetRequest::ok)
                    {
                        outcome.scan.path = target;
                        outcome.scan.format = formats.formatOfTarget(target);
                        outcome.scan.error = outcome.message;
                    }

                    state->result = std::move(outcome.scan);
                }
                catch (...)
                {
                    state->result = crashedHere(target, "the scan threw");
                }

                state->finished.store(true, std::memory_order_release);
                pool.wake();
            },
            eacp::Threads::ThreadOptions {.name = "MakeASound Scan"});
    }

    ModuleScan crashedHere(const std::string& target, std::string error) const
    {
        return crashedScan(target,
                           std::move(error),
                           formats.stampTarget(target),
                           formats.formatOfTarget(target));
    }

    ScanCoordinator& owner;
    const FormatManager& formats;

    WorkerCommand command;
    ScanMode mode = ScanMode::Subprocess;
    ScanMode runMode = ScanMode::Subprocess;
    int maxConcurrent = defaultScanJobCount();
    int timeout = 30000;
    int pollIntervalMs = 25;
    bool autoPoll = false;

    bool running = false;
    int completedCount = 0;
    int totalCount = 0;

    // In-process mode: the targets not yet started.
    Vector<std::string> pending;
    int nextPending = 0;
    Vector<InProcessJob> inProcessJobs;

    // Subprocess mode: the target of each queued or running worker.
    WorkerPool pool;
    std::map<WorkerJobId, std::string> workerTargets;

    OwningPointer<eacp::Threads::Timer> timer;
};

ScanCoordinator::ScanCoordinator(const FormatManager& formatsToUse)
    : impl(EA::makeOwned<Impl>(*this, formatsToUse))
{
}

ScanCoordinator::~ScanCoordinator() = default;

void ScanCoordinator::setMode(ScanMode modeToUse)
{
    impl->mode = modeToUse;
}

ScanMode ScanCoordinator::mode() const
{
    return impl->mode;
}

void ScanCoordinator::setWorkerCommand(WorkerCommand commandToUse)
{
    impl->command = std::move(commandToUse);
}

const WorkerCommand& ScanCoordinator::workerCommand() const
{
    return impl->command;
}

void ScanCoordinator::setMaxConcurrent(int maxConcurrentToUse)
{
    impl->maxConcurrent = std::max(maxConcurrentToUse, 1);
    impl->pool.setMaxConcurrent(impl->maxConcurrent);
}

int ScanCoordinator::maxConcurrent() const
{
    return impl->maxConcurrent;
}

void ScanCoordinator::setTimeoutMs(int timeoutToUse)
{
    impl->timeout = timeoutToUse;
    impl->pool.setTimeoutMs(timeoutToUse);
}

int ScanCoordinator::timeoutMs() const
{
    return impl->timeout;
}

void ScanCoordinator::setAutoPoll(bool shouldAutoPoll)
{
    impl->autoPoll = shouldAutoPoll;
}

void ScanCoordinator::setPollIntervalMs(int intervalToUse)
{
    impl->pollIntervalMs = std::max(intervalToUse, 1);
}

void ScanCoordinator::poll()
{
    impl->poll();
}

bool ScanCoordinator::waitForActivity(int timeoutMs)
{
    return impl->waitForActivity(timeoutMs);
}

void ScanCoordinator::start(const Vector<std::string>& targets)
{
    impl->start(targets);
}

void ScanCoordinator::cancel()
{
    impl->cancel();
}

bool ScanCoordinator::isRunning() const
{
    return impl->running;
}

int ScanCoordinator::completed() const
{
    return impl->completedCount;
}

int ScanCoordinator::total() const
{
    return impl->totalCount;
}

Vector<std::string> ScanCoordinator::inFlightTargets() const
{
    return impl->inFlightTargets();
}

} // namespace MakeASound::Hosting
