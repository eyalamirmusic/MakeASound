// A stand-in validation worker for the Scheduler suite. The scheduler's job is
// coping with workers that pass, fail, crash, hang and die at exit, and a real
// worker does those only given a plugin that does, so the suite points
// SchedulerSettings::executable here and says what to do in the jobs
// themselves. It is launched exactly as Stressor's worker is,
//
//     FakeValidateWorker --makeasound-validate <base64 JSON | @file>
//
// and answers in the same event lines (MAKEASOUND_VALIDATE:{...}). Each job's
// test name, by its start, picks what that job does:
//
//   pass...      started, a log line, finished passed
//   fail...      started, a failure, finished failed
//   crash...     started, then a real fault mid-test
//   die...       exits with code 3 before saying anything of the job
//   hang...      started, then waits a minute; a SIGTERM ends it cleanly,
//                writing the file "terminated" into the plugin's path (a
//                folder of the case's own) first
//   stubborn...  started, then ignores SIGTERM and waits a minute
//   slow:<ms>... started, waits <ms>, finished passed
//   busy:<ms>... started, then a progress event every 50 ms for <ms>,
//                finished passed
//
// and the plugin's classId, once every job is done, how the worker ends:
//
//   ...exit-crash...  faults at exit
//   ...exit-code...   exits with code 5
//   ...exit-hang...   waits a minute
//   (anything else)   exits 0
//
// Before its jobs it prints one plain line, "fake worker: <n> job(s): <test>|
// <test>...", which the scheduler hands on as the plugin's own output: the
// suite counts workers and what each was given from it. A separate executable
// rather than a mode of the test binary, because NanoTest owns that main().

#include <MakeASound/Hosting/Scan/WorkerProcess.h>
#include <MakeASound/Validator/Events.h>

#include <Miro/JSON/Json.h>
#include <Miro/Reflection/Serialize.h>

#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Time.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace
{
using MakeASound::Validator::Event;
using MakeASound::Validator::EventKind;
using MakeASound::Validator::Status;

volatile std::sig_atomic_t terminateRequested = 0;

extern "C" void onTerminate(int)
{
    terminateRequested = 1;
}

struct FakeJob
{
    std::string test;
    std::int64_t seed = 0;
    int repeat = 0;
    std::string path;
    std::string classId;
};

// The request's text: base64 of its JSON, or "@<file>" holding the JSON.
std::optional<std::string> requestText(std::string_view argument)
{
    if (argument.starts_with('@'))
    {
        try
        {
            return eacp::Files::readFile(eacp::FilePath(argument.substr(1)));
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    return eacp::Base64::decode(argument);
}

MakeASound::Vector<FakeJob> jobsOf(const std::string& json)
{
    auto jobs = MakeASound::Vector<FakeJob>();
    const auto request = Miro::Json::parse(json);

    for (const auto& entry: request["jobs"].asArray())
    {
        auto job = FakeJob();
        job.test = entry["test"].asString();
        job.seed = entry["seed"].asInteger();
        job.repeat = static_cast<int>(entry["repeat"].asInteger());
        job.path = entry["plugin"]["path"].asString();
        job.classId = entry["plugin"]["classId"].asString();
        jobs.add(std::move(job));
    }

    return jobs;
}

void send(const FakeJob& job,
          EventKind kind,
          Status status = Status::passed,
          std::string text = {})
{
    auto event = Event();
    event.kind = kind;
    event.test = job.test;
    event.seed = job.seed;
    event.repeat = job.repeat;
    event.status = status;
    event.text = std::move(text);
    event.passes = kind == EventKind::finished && status == Status::passed ? 1 : 0;
    event.failures = kind == EventKind::finished && status == Status::failed ? 1 : 0;
    event.durationMs = kind == EventKind::finished ? 1 : 0;

    const auto line = "MAKEASOUND_VALIDATE:" + Miro::toJSONString(event);

    std::fflush(stdout);
    std::fputc('\n', stdout);
    std::fputs(line.c_str(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

[[noreturn]] void fault()
{
    std::fflush(stdout);

    volatile int* volatile nowhere = nullptr;
    *nowhere = 1;

    std::abort();
}

// Waits a minute, or until a SIGTERM when `answersStop`, then writes the
// marker and exits 0.
[[noreturn]] void hang(const FakeJob& job, bool answersStop)
{
    for (auto waited = 0; waited < 60000; waited += 10)
    {
        if (answersStop && terminateRequested != 0)
        {
            const auto marker = eacp::FilePath(job.path) / "terminated";
            eacp::Files::writeFile(marker, job.test);
            std::exit(0);
        }

        eacp::Time::sleepMS(10);
    }

    std::exit(0);
}

void run(const FakeJob& job)
{
    const auto& test = job.test;

    if (test.starts_with("die"))
        std::exit(3);

    send(job, EventKind::started);

    if (test.starts_with("pass"))
    {
        send(job, EventKind::log, Status::passed, "fake log line");
        send(job, EventKind::finished, Status::passed);
    }
    else if (test.starts_with("fail"))
    {
        send(job, EventKind::failure, Status::passed, "FAILED: a fake failure");
        send(job, EventKind::finished, Status::failed);
    }
    else if (test.starts_with("crash"))
    {
        std::fprintf(stderr, "fake worker crashing in %s\n", test.c_str());
        std::fflush(stderr);
        fault();
    }
    else if (test.starts_with("hang"))
    {
        hang(job, true);
    }
    else if (test.starts_with("stubborn"))
    {
        std::signal(SIGTERM, SIG_IGN);
        hang(job, false);
    }
    else if (test.starts_with("slow:"))
    {
        eacp::Time::sleepMS(std::atoi(test.c_str() + 5));
        send(job, EventKind::finished, Status::passed);
    }
    else if (test.starts_with("busy:"))
    {
        for (auto waited = 0; waited < std::atoi(test.c_str() + 5); waited += 50)
        {
            eacp::Time::sleepMS(50);
            send(job, EventKind::progress);
        }

        send(job, EventKind::finished, Status::passed);
    }
    else
    {
        send(job,
             EventKind::finished,
             Status::error,
             "the fake worker knows no \"" + test + "\"");
    }
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 3 || std::string_view(argv[1]) != "--makeasound-validate")
        return 2;

    const auto text = requestText(argv[2]);

    if (!text.has_value())
        return 2;

    auto jobs = MakeASound::Vector<FakeJob>();

    try
    {
        jobs = jobsOf(*text);
    }
    catch (...)
    {
        return 2;
    }

    if (jobs.empty())
        return 2;

    // No fault dialog, as a real worker readies itself.
    MakeASound::Hosting::prepareWorkerProcess();
    std::signal(SIGTERM, onTerminate);

    auto names = std::string();

    for (const auto& job: jobs)
        names += (names.empty() ? "" : "|") + job.test;

    std::printf("fake worker: %d job(s): %s\n",
                static_cast<int>(jobs.size()),
                names.c_str());
    std::fflush(stdout);

    for (const auto& job: jobs)
        run(job);

    const auto& classId = jobs.back().classId;

    if (classId.find("exit-crash") != std::string::npos)
        fault();

    if (classId.find("exit-code") != std::string::npos)
        return 5;

    if (classId.find("exit-hang") != std::string::npos)
        eacp::Time::sleepMS(60000);

    return 0;
}
