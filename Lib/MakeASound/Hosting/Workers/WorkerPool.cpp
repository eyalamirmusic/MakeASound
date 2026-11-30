#include "WorkerPool.h"

#include <eacp/Core/Process/Process.h>
#include <eacp/Core/Threads/Timer.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

namespace MakeASound::Hosting
{

namespace
{
std::int64_t nowMs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

// What eacp's reader thread has read and poll() has not yet delivered. Shared
// with the reader's onOutput, so it outlives a job that moves or ends.
struct LineBuffer
{
    std::mutex lock;
    std::string pending;
};

// Takes the complete lines out of `buffer`, and with `includePartial` the
// unterminated rest as well, each without its "\n" or "\r\n".
Vector<std::string> takeLines(LineBuffer& buffer, bool includePartial)
{
    auto text = std::string();

    {
        auto guard = std::lock_guard(buffer.lock);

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
} // namespace

int defaultWorkerJobCount()
{
    const auto cores = static_cast<int>(std::thread::hardware_concurrency());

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
        std::shared_ptr<eacp::Processes::Process> process;
        std::shared_ptr<LineBuffer> lines;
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
                for (const auto& line: takeLines(*entry.lines, true))
                    entry.job.onOutputLine(line);

            if (owner.onJobFinished)
                owner.onJobFinished(entry.id, result);
        }
    }

    // How `entry` ended, or nullopt while it still runs.
    std::optional<WorkerResult> tryFinish(Entry& entry)
    {
        auto& process = *entry.process;
        auto result = WorkerResult();

        if (!process.launched())
        {
            result.end = WorkerEnd::notLaunched;
            return result;
        }

        if (process.isRunning())
        {
            const auto timeout = entry.job.timeoutMs.value_or(timeoutMs);

            if (timeout <= 0 || nowMs() - entry.startedAtMs < timeout)
                return std::nullopt;

            process.kill();
            result.exitCode = process.wait();
            result.end = WorkerEnd::timedOut;
        }
        else
        {
            // wait() reaps the child and joins the pipe readers, so it comes
            // before output() to see everything the child wrote.
            result.exitCode = process.wait();

            const auto exit = classifyWorkerExit(result.exitCode);
            result.end = exit.end;
            result.signal = exit.signal;
        }

        result.output = process.output();
        result.errorOutput = process.errorOutput();
        result.durationMs = static_cast<int>(nowMs() - entry.startedAtMs);

        return result;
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

    static void launch(Entry& entry)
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
            auto lines = std::make_shared<LineBuffer>();
            entry.lines = lines;

            // On eacp's reader thread: buffer only, poll() does the rest.
            options.onOutput = [lines](std::string_view chunk)
            {
                auto guard = std::lock_guard(lines->lock);
                lines->pending.append(chunk);
            };
        }

        entry.startedAtMs = nowMs();
        entry.process =
            std::make_shared<eacp::Processes::Process>(std::move(options));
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
                // Out of the list first: the Process's destructor reaps it.
                auto entry = std::move(running[i]);
                running.erase(running.begin() + i);
                entry.process->kill();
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

        for (auto& entry: wasRunning)
            entry.process->kill();

        updateTimer();
    }

    const Entry* findRunning(WorkerJobId id) const
    {
        for (const auto& entry: running)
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
    int pollIntervalMs = 25;
    bool autoPoll = false;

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
