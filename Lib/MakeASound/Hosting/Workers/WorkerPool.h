#pragma once

#include "WorkerExit.h"
#include "../../Common/Common.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::Hosting
{

// Identifies one job for as long as the pool lives. Never reused.
using WorkerJobId = int;

struct WorkerEnvironmentVariable
{
    std::string name;
    std::string value;
};

// One child process to run. The pool knows nothing of what it says: it starts
// `executable arguments...`, captures what it writes, and hands it back.
struct WorkerJob
{
    std::string executable;
    Vector<std::string> arguments;

    // Empty inherits this process's.
    std::string workingDirectory;

    // Set on top of this process's environment, replacing a variable of the
    // same name.
    Vector<WorkerEnvironmentVariable> environment;

    // This job's own timeout in milliseconds, in place of the pool's; zero or
    // less disables the watchdog for it.
    std::optional<int> timeoutMs;

    // Jobs sharing a non-empty group count against the pool's per-group limit
    // (setMaxPerGroup), say one group per plugin. Empty: only the pool's limit.
    std::string group;

    // stderr goes into stdout's pipe, so output holds both, interleaved as the
    // child wrote them, onOutputLine sees both, and errorOutput stays empty.
    bool mergeErrorOutput = false;

    // terminate, timeout and cancel end what the child started as well as the
    // child (eacp's killDescendants): a job object on Windows, a process group
    // on POSIX. The child then leaves the terminal's foreground group, so
    // Ctrl+C no longer reaches it, and it outlives a launcher that dies without
    // destroying the pool.
    bool killDescendants = false;

    // Each line of stdout as it arrives, without its "\n" or "\r\n", delivered
    // from poll() on the polling thread, never from eacp's reader thread. A last
    // line with no newline is delivered when the job ends, just before
    // onJobFinished. Lines stream while the child runs, so a crash keeps every
    // line written before it. A line longer than the pool's maxLineBytes() is
    // cut there and ends with workerTruncatedLineMarker; the rest of it, up to
    // its newline, is dropped.
    std::function<void(std::string_view line)> onOutputLine;
};

// Ends a line onOutputLine got cut short, in place of the bytes dropped.
inline constexpr std::string_view workerTruncatedLineMarker =
    " [...line truncated by WorkerPool]";

// How one job ended. A job that was cancelled has none: it simply stops.
struct WorkerResult
{
    WorkerEnd end = WorkerEnd::notLaunched;

    // The code eacp reports: the child's own for an exit; 128 + signal for a
    // POSIX crash, the NTSTATUS for a Windows one; whatever the kill left for a
    // timeout; -1 when it never launched.
    int exitCode = -1;

    // The signal when a POSIX child crashed; see classifyWorkerExit().
    int signal = 0;

    // Everything captured, partial when the child crashed or was killed.
    std::string output;
    std::string errorOutput;

    // From launch to the moment the pool saw it end.
    int durationMs = 0;

    // The job was asked to stop (WorkerPool::stop, or a timeout with a stop
    // grace that the request reached): `end` is still how it actually ended, a
    // crash by SIGTERM, say, except that a timeout always reads timedOut.
    bool stopRequested = false;

    // Lines onOutputLine got cut at maxLineBytes(). output keeps them whole.
    int truncatedLines = 0;

    bool succeeded() const noexcept
    {
        return end == WorkerEnd::exited && exitCode == 0;
    }
};

// What ended a crashed worker, as reports word it: "signal 11" where there was a
// signal, "exit code N" otherwise (a Windows exception status).
std::string crashCause(const WorkerResult& result);

// Runs child processes, N at a time, and reports each as it ends.
//
// A plain message-thread object with no thread of its own: all its state moves
// inside poll(), and every callback fires from whoever called it (an onOutput
// chunk from eacp's pipe reader thread is only buffered there, under a lock,
// and becomes lines in poll()). A console tool or a test drives poll() in a
// loop, sleeping in waitForActivity() between polls; a GUI app lets
// setAutoPoll(true) drive it from an eacp timer.
//
// Callbacks may add jobs, cancel any job, or cancel everything. They may not
// destroy the pool.
class WorkerPool
{
public:
    WorkerPool();
    ~WorkerPool();

    WorkerPool(const WorkerPool&) = delete;
    WorkerPool& operator=(const WorkerPool&) = delete;

    // Children running at once, at least 1. Defaults to defaultWorkerJobCount().
    // A lower limit lets running jobs finish rather than killing any.
    void setMaxConcurrent(int maxConcurrentToUse);
    int maxConcurrent() const;

    // Children of one WorkerJob::group running at once; zero or less (the
    // default) means no limit beyond maxConcurrent(). A queued job whose group
    // is full waits while later jobs of other groups start.
    void setMaxPerGroup(int maxPerGroupToUse);
    int maxPerGroup() const;

    // How long one job may run before the pool kills it, unless the job sets
    // its own; zero or less disables the watchdog. Defaults to 30 s. Read at
    // each poll(), so a change reaches jobs already running.
    void setTimeoutMs(int timeoutToUse);
    int timeoutMs() const;

    // How long a job asked to stop gets before the pool kills it. Above zero,
    // an overdue job is first asked (eacp's Process::requestStop: SIGTERM on
    // POSIX) and killed only if it still runs after this long; it reports
    // timedOut either way. Zero or less (the default) kills at once. Windows
    // cannot deliver the request to a child started without a console window,
    // which is how the pool starts them, so there the kill is always at once.
    void setStopGraceMs(int graceToUse);
    int stopGraceMs() const;

    // The longest line onOutputLine sees, in bytes; a longer one is cut (see
    // WorkerJob::onOutputLine), which bounds the line buffer of a child that
    // floods without a newline. A "\r" before the newline counts toward it. At
    // least 1; defaults to 8 MiB. A job reads it when it starts.
    // WorkerResult::output is eacp's capture and stays whole.
    void setMaxLineBytes(int maxLineBytesToUse);
    int maxLineBytes() const;

    // Drives poll() from an eacp timer on the message thread while there is
    // work. Off by default: a console tool or a test has no loop for the timer
    // to tick on, and a timer behind a test that polls itself would race it.
    void setAutoPoll(bool shouldAutoPoll);
    void setPollIntervalMs(int intervalToUse);

    // Queues a job and returns its id. Nothing starts until the next poll(), so
    // a caller can queue a batch and set up its bookkeeping first.
    WorkerJobId add(WorkerJob job);

    // Delivers streamed lines, reaps finished jobs, kills overdue ones and
    // starts queued ones up to the limits, in that order. Cheap and safe when
    // there is nothing to do.
    void poll();

    // Blocks the calling thread until poll() has something to do, or for at
    // most `timeoutMs`: a running job wrote a whole line or ended, a job's
    // timeout or stop grace came due, a queued job can start, or wake() was
    // called. Returns at once when one of those is already so, and returns
    // whether one of them ended the wait rather than `timeoutMs`. It never
    // polls itself: a loop calls poll() after it either way. An idle pool
    // still waits, for wake() or the timeout. Call it from the polling thread.
    bool waitForActivity(int timeoutMs);

    // Ends a waitForActivity() in progress, or makes the next one return at
    // once. Safe from any thread: for work of the caller's own, beside the
    // pool's, that the polling thread must see (a thread that finished).
    void wake();

    // Asks a running job to stop, and kills it if it still runs stopGraceMs()
    // later (at once with no grace, or where the request cannot be sent).
    // Unlike cancel() the job still reports, from a later poll(), with
    // WorkerResult::stopRequested set. Returns false for a job that is not
    // running, or was already asked.
    bool stop(WorkerJobId id);

    // Drops a queued job, or kills a running one and waits for it to go. A
    // cancelled job reports nothing, no lines still buffered and no
    // onJobFinished. Returns false for an id that is neither queued nor running.
    bool cancel(WorkerJobId id);

    // cancel() for every job, queued or running.
    void cancelAll();

    bool isIdle() const;
    int runningCount() const;
    int queuedCount() const;
    bool isRunning(WorkerJobId id) const;
    bool isQueued(WorkerJobId id) const;

    // The running jobs, in the order they started.
    Vector<WorkerJobId> runningJobs() const;

    // Callbacks, all delivered from poll().
    // A child was just launched, or failed to: the matching onJobFinished then
    // reports notLaunched from the next poll().
    std::function<void(WorkerJobId)> onJobStarted;
    std::function<void(WorkerJobId, const WorkerResult&)> onJobFinished;

    // A poll() in which at least one job finished left nothing running or
    // queued.
    std::function<void()> onAllFinished;

private:
    struct Impl;
    OwningPointer<Impl> impl;
};

// The default pool size: this machine's hardware concurrency, clamped to 1..8.
// Each worker typically loads a whole plugin, so past a handful a run is bound
// by memory and disk rather than cores.
int defaultWorkerJobCount();

} // namespace MakeASound::Hosting
