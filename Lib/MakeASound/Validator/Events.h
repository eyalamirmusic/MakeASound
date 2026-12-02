#pragma once

#include "../Common/Common.h"

// ReflectEnum.h as well as ReflectMacro.h: the enums reflect by enumerator name.
#include <Miro/Reflection/ReflectEnum.h>
#include <Miro/Reflection/ReflectMacro.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace MakeASound::Validator
{

// How a test ended. `error` is the test never getting to judge the plugin: it
// would not load, the test threw, or (in a worker's parent) the process died or
// timed out. `skipped` carries its reason.
enum class Status
{
    passed,
    failed,
    error,
    skipped
};

std::string_view toString(Status status) noexcept;

enum class EventKind
{
    started, // the job began; `seed` is the run's
    log, // a line of the test's log
    failure, // an expectation failed; `text` says which
    finished, // the job ended: `status`, `passes`, `failures`, `durationMs`
    progress // the job is still making progress; nothing to record
};

// One thing a running job reports, in the order it happened. Flat and reflected,
// so a worker process writes each as a line of JSON the moment it happens and a
// crash keeps everything before it; the parent folds them back with
// ResultBuilder exactly as the in-process Runner does.
struct Event
{
    MIRO_REFLECT(
        kind, test, text, status, passes, failures, durationMs, seed, repeat)

    EventKind kind = EventKind::log;
    std::string test;
    std::string text;
    Status status = Status::passed;
    int passes = 0;
    int failures = 0;
    std::int64_t durationMs = 0;
    std::int64_t seed = 0;
    int repeat = 0;
};

using EventSink = std::function<void(const Event&)>;

// What one job (one test, one plugin, one repeat) came to.
struct TestResult
{
    MIRO_REFLECT(test, status, durationMs, seed, repeat, passes, failures, messages)

    std::string test;
    Status status = Status::passed;
    std::int64_t durationMs = 0;

    // The run's seed, which with the test's name and the repeat reproduces it.
    std::int64_t seed = 0;
    int repeat = 0;

    int passes = 0;
    int failures = 0;

    // The test's log, failures included, in order. A skipped test's reason.
    Vector<std::string> messages;
};

// Folds a job's events into its result. The Runner reports through one, and a
// worker's parent rebuilds the result from the lines it read the same way, so a
// worker that died mid-test still has every line up to the crash (finishAsError).
class ResultBuilder
{
public:
    void add(const Event& event);

    // The job ended without its `finished` event (a crash, a timeout): an error
    // with `reason` appended, keeping what was logged.
    void finishAsError(std::string_view reason, std::int64_t durationMs);

    bool isFinished() const noexcept { return finished; }
    const TestResult& result() const noexcept { return built; }

private:
    TestResult built;
    bool finished = false;
};

} // namespace MakeASound::Validator
