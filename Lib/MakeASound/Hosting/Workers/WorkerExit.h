#pragma once

namespace MakeASound::Hosting
{

// How a worker process ended.
enum class WorkerEnd
{
    // It ran to its end and returned exitCode, zero or not.
    exited,

    // The OS ended it for a fault: a signal on POSIX, an exception status (an
    // access violation, a stack overflow) on Windows.
    crashed,

    // It outlived its timeout and the pool killed it.
    timedOut,

    // It never started: no such executable, or the spawn failed.
    notLaunched
};

// What an exit code says about how a process ended, as eacp reports codes.
struct WorkerExit
{
    WorkerEnd end = WorkerEnd::exited;

    // The POSIX signal that ended it when it crashed there; 0 otherwise (and
    // always on Windows, which has no signals).
    int signal = 0;
};

// Classifies a reaped child's exit code. One TU per platform
// (WorkerExit-<os>.cpp):
//
//   POSIX    eacp reports a death by signal N as 128 + N, so 129..192 reads as
//            a crash by that signal. A child that calls exit(130) itself is
//            indistinguishable and reads as one too, the way a shell sees it.
//   Windows  an NTSTATUS error code (0xC0000000 and up: 0xC0000005 for an
//            access violation, 0xC00000FD for a stack overflow) is a crash.
//            abort() is not one: the CRT ends the process with exit code 3,
//            which reads as a plain exit.
WorkerExit classifyWorkerExit(int exitCode) noexcept;

} // namespace MakeASound::Hosting
