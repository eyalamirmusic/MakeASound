// A stand-in scan worker for the scan suites. The coordinator's job is coping
// with workers that misbehave, and a real one misbehaves only given a plugin that
// does, so the tests point it here and pick the behaviour on the command line:
//
//     FakeScanWorker --fake-worker <mode> [--delay <ms>] <target>
//
//   ok        prints plugin-like noise around a valid result line, exits 0
//   worker    the real worker, runScanWorkerIfRequested over a stub format
//             (needs --makeasound-scan before the target)
//   formats   the real worker over this platform's real formats, for the
//             fixture plugins (needs --makeasound-scan before the target)
//   old       answers with Tamber Plug's TAMBERPLUG_SCAN: marker, exits 0
//   garbage   prints junk and no result line, exits 0
//   crash     prints to stderr and exits 3
//   abort     dies on a signal, the way a plugin really crashes
//   hang      sleeps for a minute, waiting to be killed
//
// And for the worker pool's suite, which reads output rather than scans:
//
//   stream        writes a line, flushes, waits --pause ms (default 3000), then
//                 a CRLF line and a last line with no newline, exits 0
//   stream-crash  writes a line and half of another, flushes, then faults
//   segfault      faults at once: a real access violation, as a plugin crashes
//   spawn         starts a "hang" child that shares its stdout, then hangs
//   env           prints $MAKEASOUND_WORKER_TEST and its working directory
//   stamp         waits --pause ms (default 300), prints "stamp <ns>" with
//                 steady_clock's count (one clock for the whole machine) and
//                 flushes, then exits 200 ms later
//   flood         prints --size bytes (default 1 MB) of 'x' with no newline,
//                 then a newline and an "after" line, exits 0
//   stubborn      ignores SIGTERM, says so on a line, then hangs: only a kill
//                 ends it
//
// The target is always the last argument, which is how the coordinator builds a
// command line. A separate executable rather than a mode of the test binary,
// because NanoTest owns that main().

#include "HostingTestFormats.h"

#include <Miro/Reflection/Serialize.h>

#include <eacp/Core/Process/Process.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

namespace
{
using namespace HostingTestFormats;

std::string argumentAfter(int argc, char** argv, const char* name)
{
    for (auto i = 1; i < argc - 1; ++i)
        if (argv[i] != nullptr && std::string(argv[i]) == name)
            return argv[i + 1];

    return {};
}

void sleepMs(int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// A real fault, not a raise(): the pool must tell the OS's verdict apart from
// an exit code, and on Windows only an exception status is one. No fault
// dialog first, as a real scan worker would ask.
[[noreturn]] void fault()
{
    prepareWorkerProcess();

    volatile int* volatile nowhere = nullptr;
    *nowhere = 1;

    std::abort();
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;

    const auto mode = argumentAfter(argc, argv, "--fake-worker");
    const auto delay = argumentAfter(argc, argv, "--delay");
    const auto target = std::string(argv[argc - 1]);

    if (!delay.empty())
        std::this_thread::sleep_for(std::chrono::milliseconds(std::stoi(delay)));

    if (mode == "worker" || mode == "formats")
    {
        auto formats = FormatManager();

        if (mode == "formats")
            formats.addDefaultFormats();
        else
            formats.add(EA::makeOwned<StubFileFormat>());

        std::printf("[StubPlugin] chatter before the answer");

        if (const auto code = runScanWorkerIfRequested(argc, argv, formats))
            return *code;

        return 1;
    }

    if (mode == "hang")
    {
        std::this_thread::sleep_for(std::chrono::seconds(60));
        return 0;
    }

    if (mode == "crash")
    {
        std::fprintf(stderr, "fake worker refusing to scan %s\n", target.c_str());
        return 3;
    }

    if (mode == "abort")
        std::abort();

    if (mode == "segfault")
        fault();

    if (mode == "stream" || mode == "stream-crash")
    {
        std::printf(mode == "stream" ? "first line\n" : "before the crash\n");
        std::fflush(stdout);

        if (mode == "stream-crash")
        {
            std::printf("half");
            std::fflush(stdout);
            sleepMs(100);
            fault();
        }

        const auto pause = argumentAfter(argc, argv, "--pause");
        sleepMs(pause.empty() ? 3000 : std::stoi(pause));

        std::printf("second line\r\nunterminated");
        return 0;
    }

    if (mode == "spawn")
    {
        // The child inherits this process's stdout, so a pool reading it sees
        // end-of-file only once both are gone.
        auto options = eacp::Processes::ProcessOptions();
        options.executable = argv[0];
        options.arguments = {"--fake-worker", "hang", target};
        options.captureOutput = false;
        options.noWindow = true;

        auto child = eacp::Processes::Process(std::move(options));

        std::printf("spawned %ld\n", child.id());
        std::fflush(stdout);
        sleepMs(60000);
        return 0;
    }

    if (mode == "stamp")
    {
        const auto pause = argumentAfter(argc, argv, "--pause");
        sleepMs(pause.empty() ? 300 : std::stoi(pause));

        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        const auto ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();

        std::printf("stamp %lld\n", static_cast<long long>(ns));
        std::fflush(stdout);
        sleepMs(200);
        return 0;
    }

    if (mode == "flood")
    {
        const auto size = argumentAfter(argc, argv, "--size");
        const auto bytes = size.empty() ? 1000000 : std::stoi(size);
        const auto line = std::string(static_cast<std::size_t>(bytes), 'x');

        std::fwrite(line.data(), 1, line.size(), stdout);
        std::printf("\nafter\n");
        return 0;
    }

    if (mode == "stubborn")
    {
        std::signal(SIGTERM, SIG_IGN);
        std::printf("ignoring SIGTERM\n");
        std::fflush(stdout);
        sleepMs(60000);
        return 0;
    }

    if (mode == "env")
    {
        const auto* value = std::getenv("MAKEASOUND_WORKER_TEST");

        std::printf("env=%s\n", value != nullptr ? value : "");
        std::printf("cwd=%s\n", std::filesystem::current_path().string().c_str());
        return 0;
    }

    if (mode == "garbage")
    {
        std::printf("not json at all\n{\"half\": \n");
        return 0;
    }

    const auto scan = StubFileFormat().scan(target);

    if (mode == "old")
    {
        std::printf("TAMBERPLUG_SCAN:%s\n", Miro::toJSONString(scan).c_str());
        return 0;
    }

    std::printf("[FakePlugin] loading %s\n", target.c_str());
    std::printf("%s\n", encodeScanResult(scan).c_str());
    std::printf("[FakePlugin] goodbye\n");

    return 0;
}
