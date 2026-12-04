#include "WorkerPool.h"

#include <eacp/Core/Process/Process.h>
#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/Timer.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>

namespace MakeASound::Hosting
{

std::string crashCause(const WorkerResult& result)
{
    return result.signal != 0 ? "signal " + std::to_string(result.signal)
                              : "exit code " + std::to_string(result.exitCode);
}

// Named rather than anonymous: Impl holds these types, and GCC warns
// (-Wsubobject-linkage) when a unity build includes this file into its chunk.
namespace WorkerPoolDetail
{
using Clock = std::chrono::steady_clock;

constexpr auto never = std::numeric_limits<std::int64_t>::max();

std::int64_t nowMs()
{
    const auto now = Clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

// What waitForActivity() sleeps on. Raised from eacp's reader threads (a whole
// line arrived) and the exit watchers (a child ended), each after it changed
// what hasWorkNow() reads, so a raise is only a hint to look again; woken by
// wake(), which has no state behind it. Either one nobody waits for yet is
// kept, so the next wait sees it at once.
struct ActivitySignal
{
    enum class Outcome
    {
        timedOut,
        raised,
        woken
    };

    void raise() { set(raised); }
    void wake() { set(woken); }

    // Until a raise or a wake, or `deadlineMs` on nowMs()'s clock. Lowers what
    // it returns: a wake first, since a raise is looked into anyway.
    Outcome waitUntil(std::int64_t deadlineMs)
    {
        const auto deadline = eacp::Threads::SteadyDeadline::from(
            Clock::time_point(std::chrono::milliseconds(deadlineMs)));

        auto guard = eacp::Threads::ScopedLock(lock);
        changed.waitUntil(guard, deadline, [this] { return raised || woken; });

        if (std::exchange(woken, false))
            return Outcome::woken;

        return std::exchange(raised, false) ? Outcome::raised : Outcome::timedOut;
    }

private:
    void set(bool& flag)
    {
        {
            auto guard = eacp::Threads::ScopedLock(lock);
            flag = true;
        }

        changed.notifyAll();
    }

    eacp::Threads::Mutex lock;
    eacp::Threads::ConditionVariable changed;
    bool raised = false;
    bool woken = false;
};

// What eacp's reader thread has read and poll() has not yet delivered. Shared
// with the reader's onOutput, so it outlives a job that moves or ends. A line
// past maxLineBytes is cut there, marked, and the rest of it dropped, so a
// child that floods without a newline costs at most that much here.
struct LineBuffer
{
    explicit LineBuffer(int maxLineBytesToUse)
        : maxLineBytes(maxLineBytesToUse)
    {
    }

    // On eacp's reader thread. Returns whether `chunk` completed a line.
    bool append(std::string_view chunk)
    {
        auto guard = eacp::Threads::ScopedLock(lock);
        auto completed = false;

        while (!chunk.empty())
        {
            const auto newline = chunk.find('\n');
            appendToLine(chunk.substr(0, newline));

            if (newline == std::string_view::npos)
                break;

            pending.push_back('\n');
            lineBytes = 0;
            discarding = false;
            completed = true;
            chunk.remove_prefix(newline + 1);
        }

        hasLine = hasLine || completed;
        return completed;
    }

    bool hasCompleteLine()
    {
        auto guard = eacp::Threads::ScopedLock(lock);
        return hasLine;
    }

    int truncated()
    {
        auto guard = eacp::Threads::ScopedLock(lock);
        return truncatedLines;
    }

    eacp::Threads::Mutex lock;
    std::string pending;
    bool hasLine = false;

private:
    // Needs `lock` held.
    void appendToLine(std::string_view part)
    {
        if (discarding)
            return;

        const auto room = static_cast<std::size_t>(maxLineBytes - lineBytes);

        if (part.size() <= room)
        {
            pending.append(part);
            lineBytes += static_cast<int>(part.size());
            return;
        }

        pending.append(part.substr(0, room));
        pending.append(workerTruncatedLineMarker);
        lineBytes = maxLineBytes;
        discarding = true;
        ++truncatedLines;
    }

    const int maxLineBytes;
    int lineBytes = 0;
    bool discarding = false;
    int truncatedLines = 0;
};

// Takes the complete lines out of `buffer`, and with `includePartial` the
// unterminated rest as well, each without its "\n" or "\r\n".
Vector<std::string> takeLines(LineBuffer& buffer, bool includePartial)
{
    auto text = std::string();

    {
        auto guard = eacp::Threads::ScopedLock(buffer.lock);
        buffer.hasLine = false;

        if (includePartial)
        {
            text.swap(buffer.pending);
        }
        else
        {
            const auto end = buffer.pending.rfind('\n');

            if (end == std::string::npos)
                return {};

            text = buffer.pending.substr(0, end + 1);
            buffer.pending.erase(0, end + 1);
        }
    }

    auto lines = Vector<std::string>();
    auto start = std::size_t(0);

    while (start < text.size())
    {
        auto end = text.find('\n', start);
        const auto terminated = end != std::string::npos;

        if (!terminated)
            end = text.size();

        auto line = text.substr(start, end - start);

        if (terminated && !line.empty() && line.back() == '\r')
            line.pop_back();

        lines.add(std::move(line));
        start = end + 1;
    }

    return lines;
}

// Waits for one child on a thread of its own, so that its end raises the
// signal. eacp's wait() joins the pipe readers before it reaps, so once
// `ended` is set the captured output is whole. The Process must outlive this:
// the destructor joins the thread.
struct ExitWatch
{
    ExitWatch(eacp::Processes::Process& process,
              std::shared_ptr<ActivitySignal> signal)
        : thread(
              [this, &process, signal]
              {
                  exitCode = process.wait();
                  ended.store(true, std::memory_order_release);
                  signal->raise();
              },
              eacp::Threads::ThreadOptions {.name = "MakeASound Worker Exit"})
    {
    }

    ~ExitWatch() { join(); }

    ExitWatch(const ExitWatch&) = delete;
    ExitWatch& operator=(const ExitWatch&) = delete;

    bool hasEnded() const { return ended.load(std::memory_order_acquire); }

    void join() { thread.join(); }

    // Written by the thread before `ended`, read after it.
    int exitCode = -1;
    std::atomic<bool> ended {false};

    // Last: it starts once the rest exists.
    eacp::Threads::Thread thread;
};
} // namespace WorkerPoolDetail

using namespace WorkerPoolDetail;

int defaultWorkerJobCount()
{
    const auto cores = eacp::Threads::hardwareConcurrency();

    return std::clamp(cores, 1, 8);
}

struct WorkerPool::Impl
{
    // One job, queued or running.
    struct Entry
    {
        WorkerJobId id = 0;
        WorkerJob job;
        std::int64_t startedAtMs = 0;

        // Asked to stop (stop(), or a timeout with a grace), and when.
        bool stopRequested = false;
        std::int64_t stopRequestedAtMs = 0;

        // Its timeout came due: it reports timedOut however it then ends.
        bool timingOut = false;

        // Killed, and only its end is awaited.
        bool killed = false;

        std::shared_ptr<eacp::Processes::Process> process;
        std::shared_ptr<LineBuffer> lines;

        // Last, so it is destroyed first: it joins the thread waiting on
        // `process`. Null when the child never launched.
        std::shared_ptr<ExitWatch> exit;
    };

    explicit Impl(WorkerPool& ownerToUse)
        : owner(ownerToUse)
    {
    }

    ~Impl()
    {
        timer = nullptr;
        cancelAll();
    }

    WorkerJobId add(WorkerJob job)
    {
        auto& entry = queued.create();
        entry.id = nextId++;
        entry.job = std::move(job);

        const auto id = entry.id;
        updateTimer();

        return id;
    }

    void poll()
    {
        deliverLiveLines();

        const auto finishedAny = reapFinished();

        launchUpToLimit();

        if (finishedAny && isIdle() && owner.onAllFinished)
            owner.onAllFinished();

        updateTimer();
    }

    // A raise that left nothing to do (a cancelled job's end, a line already
    // delivered) goes back to sleep, so the wait ends only for real work.
    bool waitForActivity(int waitMs)
    {
        const auto callerDeadline = nowMs() + std::max(waitMs, 0);

        while (true)
        {
            if (hasWorkNow())
                return true;

            auto deadline = callerDeadline;
            auto jobDue = false;

            for (const auto& entry: running)
            {
                const auto due = deadlineOf(entry);

                if (due <= deadline)
                {
                    deadline = due;
                    jobDue = true;
                }
            }

            switch (signal->waitUntil(deadline))
            {
                case ActivitySignal::Outcome::woken:
                    return true;

                case ActivitySignal::Outcome::timedOut:
                    return jobDue;

                case ActivitySignal::Outcome::raised:
                    break;
            }
        }
    }

    // Whether poll() would act right now, with no need to wait: a queued job
    // can start, or a running one ended, never launched or has whole lines.
    bool hasWorkNow() const
    {
        if (running.size() < maxConcurrent && nextLaunchable() >= 0)
            return true;

        for (const auto& entry: running)
        {
            if (entry.exit == nullptr || entry.exit->hasEnded())
                return true;

            if (entry.lines != nullptr && entry.lines->hasCompleteLine())
                return true;
        }

        return false;
    }

    // When poll() must next act on a running `entry` that has not ended: its
    // stop grace runs out, or its timeout comes due.
    std::int64_t deadlineOf(const Entry& entry) const
    {
        if (entry.killed)
            return never;

        if (entry.stopRequested)
            return entry.stopRequestedAtMs + std::max(stopGraceMs, 0);

        const auto timeout = entry.job.timeoutMs.value_or(timeoutMs);

        if (timeout <= 0)
            return never;

        return entry.startedAtMs + timeout;
    }

    // Lines that arrived since the last poll, from every running job.
    void deliverLiveLines()
    {
        for (auto id: runningJobs())
        {
            const auto* entry = findRunning(id);

            if (entry == nullptr || entry->lines == nullptr)
                continue;

            auto lines = takeLines(*entry->lines, false);

            // A copy: the callback may cancel the job, and `entry` with it.
            auto callback = entry->job.onOutputLine;

            for (const auto& line: lines)
            {
                if (findRunning(id) == nullptr)
                    break;

                callback(line);
            }
        }
    }

    // Reports every job that has ended, one at a time: each callback may add or
    // cancel jobs, so the search starts over after it.
    bool reapFinished()
    {
        auto finishedAny = false;

        while (true)
        {
            auto index = -1;
            auto result = WorkerResult();

            for (auto i = 0; i < running.size(); ++i)
            {
                if (auto ended = tryFinish(running[i]))
                {
                    index = i;
                    result = std::move(*ended);
                    break;
                }
            }

            if (index < 0)
                return finishedAny;

            auto entry = std::move(running[index]);
            running.erase(running.begin() + index);
            finishedAny = true;

            // wait() has joined the reader, so the buffer holds the whole tail.
            if (entry.lines != nullptr)
            {
                for (const auto& line: takeLines(*entry.lines, true))
                    entry.job.onOutputLine(line);

                result.truncatedLines = entry.lines->truncated();
            }

            if (owner.onJobFinished)
                owner.onJobFinished(entry.id, result);
        }
    }

    // How `entry` ended, or nullopt while it still runs. Asks an overdue job
    // to stop when there is a grace, and kills one past its grace or with none.
    std::optional<WorkerResult> tryFinish(Entry& entry)
    {
        auto& process = *entry.process;
        auto result = WorkerResult();

        if (entry.exit == nullptr)
        {
            result.end = WorkerEnd::notLaunched;
            result.stopRequested = entry.stopRequested;
            return result;
        }

        if (!entry.exit->hasEnded())
        {
            const auto now = nowMs();

            if (now < deadlineOf(entry))
                return std::nullopt;

            if (!entry.stopRequested)
            {
                entry.timingOut = true;

                if (stopGraceMs > 0 && requestStop(entry, now))
                    return std::nullopt;
            }

            process.kill();
            entry.exit->join();
        }

        result.exitCode = entry.exit->exitCode;

        if (entry.timingOut)
        {
            result.end = WorkerEnd::timedOut;
        }
        else
        {
            const auto exit = classifyWorkerExit(result.exitCode);
            result.end = exit.end;
            result.signal = exit.signal;
        }

        result.stopRequested = entry.stopRequested;
        result.output = process.output();
        result.errorOutput = process.errorOutput();
        result.durationMs = static_cast<int>(nowMs() - entry.startedAtMs);

        return result;
    }

    // Sends `entry` the stop request, and returns whether it went out; its
    // grace starts if it did.
    static bool requestStop(Entry& entry, std::int64_t now)
    {
        if (!entry.process->requestStop())
            return false;

        entry.stopRequested = true;
        entry.stopRequestedAtMs = now;
        return true;
    }

    bool stop(WorkerJobId id)
    {
        auto* entry = findRunningEntry(id);

        if (entry == nullptr || entry->stopRequested || entry->killed)
            return false;

        if (entry->exit == nullptr || entry->exit->hasEnded())
        {
            entry->stopRequested = true;
            return true;
        }

        if (stopGraceMs <= 0 || !requestStop(*entry, nowMs()))
        {
            entry->stopRequested = true;
            entry->killed = true;
            entry->process->kill();
        }

        return true;
    }

    void launchUpToLimit()
    {
        while (running.size() < maxConcurrent)
        {
            const auto index = nextLaunchable();

            if (index < 0)
                return;

            auto entry = std::move(queued[index]);
            queued.erase(queued.begin() + index);

            launch(entry);

            const auto id = entry.id;
            running.add(std::move(entry));

            // Last: the callback may add or cancel, which moves the lists.
            if (owner.onJobStarted)
                owner.onJobStarted(id);
        }
    }

    // The first queued job whose group has room, or -1.
    int nextLaunchable() const
    {
        for (auto i = 0; i < queued.size(); ++i)
        {
            const auto& group = queued[i].job.group;

            if (group.empty() || maxPerGroup <= 0)
                return i;

            auto inGroup = 0;

            for (const auto& entry: running)
                if (entry.job.group == group)
                    ++inGroup;

            if (inGroup < maxPerGroup)
                return i;
        }

        return -1;
    }

    void launch(Entry& entry)
    {
        auto options = eacp::Processes::ProcessOptions();
        const auto& job = entry.job;

        options.executable = job.executable;
        options.arguments = job.arguments;
        options.workingDirectory = job.workingDirectory;

        for (const auto& variable: job.environment)
        {
            auto& copy = options.environment.create();
            copy.name = variable.name;
            copy.value = variable.value;
        }

        options.captureOutput = true;
        options.mergeErrorOutput = job.mergeErrorOutput;
        options.killDescendants = job.killDescendants;
        options.noWindow = true;

        if (job.onOutputLine)
        {
            auto lines = std::make_shared<LineBuffer>(maxLineBytes);
            entry.lines = lines;

            // On eacp's reader thread: buffer only, poll() does the rest.
            options.onOutput = [lines, wake = signal](std::string_view chunk)
            {
                if (lines->append(chunk))
                    wake->raise();
            };
        }

        entry.startedAtMs = nowMs();
        entry.process =
            std::make_shared<eacp::Processes::Process>(std::move(options));

        if (entry.process->launched())
            entry.exit = std::make_shared<ExitWatch>(*entry.process, signal);
    }

    // Kills a child that has not ended. One that has is reaped already, so
    // its pid may be another process's by now.
    static void kill(Entry& entry)
    {
        if (entry.exit != nullptr && !entry.exit->hasEnded())
            entry.process->kill();
    }

    bool cancel(WorkerJobId id)
    {
        for (auto i = 0; i < queued.size(); ++i)
        {
            if (queued[i].id == id)
            {
                queued.erase(queued.begin() + i);
                updateTimer();
                return true;
            }
        }

        for (auto i = 0; i < running.size(); ++i)
        {
            if (running[i].id == id)
            {
                // Out of the list first. Going out of scope joins the exit
                // watch, then the Process's destructor finishes the child.
                auto entry = std::move(running[i]);
                running.erase(running.begin() + i);
                kill(entry);
                updateTimer();
                return true;
            }
        }

        return false;
    }

    void cancelAll()
    {
        auto wasRunning = std::move(running);
        running = Vector<Entry>();
        queued = Vector<Entry>();

        // Every kill first, then the waits, as `wasRunning` goes.
        for (auto& entry: wasRunning)
            kill(entry);

        updateTimer();
    }

    const Entry* findRunning(WorkerJobId id) const
    {
        for (const auto& entry: running)
            if (entry.id == id)
                return &entry;

        return nullptr;
    }

    Entry* findRunningEntry(WorkerJobId id)
    {
        for (auto& entry: running)
            if (entry.id == id)
                return &entry;

        return nullptr;
    }

    bool isIdle() const { return running.empty() && queued.empty(); }

    Vector<WorkerJobId> runningJobs() const
    {
        auto ids = Vector<WorkerJobId>();

        for (const auto& entry: running)
            ids.add(entry.id);

        return ids;
    }

    // A timer exists while auto-polling has work to drive.
    void updateTimer()
    {
        if (!autoPoll || isIdle())
        {
            timer = nullptr;
            return;
        }

        if (timer == nullptr)
            timer = EA::makeOwned<eacp::Threads::Timer>(
                [this] { poll(); }, eacp::Time::MS {pollIntervalMs});
    }

    WorkerPool& owner;

    int maxConcurrent = defaultWorkerJobCount();
    int maxPerGroup = 0;
    int timeoutMs = 30000;
    int stopGraceMs = 0;
    int maxLineBytes = 8 * 1024 * 1024;
    int pollIntervalMs = 25;
    bool autoPoll = false;

    std::shared_ptr<ActivitySignal> signal = std::make_shared<ActivitySignal>();

    WorkerJobId nextId = 1;
    Vector<Entry> queued;
    Vector<Entry> running;
    OwningPointer<eacp::Threads::Timer> timer;
};

WorkerPool::WorkerPool()
    : impl(EA::makeOwned<Impl>(*this))
{
}

WorkerPool::~WorkerPool() = default;

void WorkerPool::setMaxConcurrent(int maxConcurrentToUse)
{
    impl->maxConcurrent = std::max(maxConcurrentToUse, 1);
}

int WorkerPool::maxConcurrent() const
{
    return impl->maxConcurrent;
}

void WorkerPool::setMaxPerGroup(int maxPerGroupToUse)
{
    impl->maxPerGroup = std::max(maxPerGroupToUse, 0);
}

int WorkerPool::maxPerGroup() const
{
    return impl->maxPerGroup;
}

void WorkerPool::setTimeoutMs(int timeoutToUse)
{
    impl->timeoutMs = timeoutToUse;
}

int WorkerPool::timeoutMs() const
{
    return impl->timeoutMs;
}

void WorkerPool::setStopGraceMs(int graceToUse)
{
    impl->stopGraceMs = std::max(graceToUse, 0);
}

int WorkerPool::stopGraceMs() const
{
    return impl->stopGraceMs;
}

void WorkerPool::setMaxLineBytes(int maxLineBytesToUse)
{
    impl->maxLineBytes = std::max(maxLineBytesToUse, 1);
}

int WorkerPool::maxLineBytes() const
{
    return impl->maxLineBytes;
}

void WorkerPool::setAutoPoll(bool shouldAutoPoll)
{
    impl->autoPoll = shouldAutoPoll;
    impl->updateTimer();
}

void WorkerPool::setPollIntervalMs(int intervalToUse)
{
    impl->pollIntervalMs = std::max(intervalToUse, 1);
}

WorkerJobId WorkerPool::add(WorkerJob job)
{
    return impl->add(std::move(job));
}

void WorkerPool::poll()
{
    impl->poll();
}

bool WorkerPool::waitForActivity(int timeoutMs)
{
    return impl->waitForActivity(timeoutMs);
}

void WorkerPool::wake()
{
    impl->signal->wake();
}

bool WorkerPool::stop(WorkerJobId id)
{
    return impl->stop(id);
}

bool WorkerPool::cancel(WorkerJobId id)
{
    return impl->cancel(id);
}

void WorkerPool::cancelAll()
{
    impl->cancelAll();
}

bool WorkerPool::isIdle() const
{
    return impl->isIdle();
}

int WorkerPool::runningCount() const
{
    return impl->running.size();
}

int WorkerPool::queuedCount() const
{
    return impl->queued.size();
}

bool WorkerPool::isRunning(WorkerJobId id) const
{
    return impl->findRunning(id) != nullptr;
}

bool WorkerPool::isQueued(WorkerJobId id) const
{
    for (const auto& entry: impl->queued)
        if (entry.id == id)
            return true;

    return false;
}

Vector<WorkerJobId> WorkerPool::runningJobs() const
{
    return impl->runningJobs();
}

} // namespace MakeASound::Hosting
