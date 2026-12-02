#include "Runner.h"
#include "Locale.h"
#include "Random.h"
#include "TestContext.h"

#include <chrono>
#include <exception>
#include <utility>

namespace MakeASound::Validator
{

namespace
{
std::int64_t millisecondsSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - start)
        .count();
}

// The events of one job, to the caller's sink and into the result.
struct JobReporter
{
    void operator()(const Event& event)
    {
        builder.add(event);

        if (sink)
            sink(event);
    }

    ResultBuilder builder;
    const EventSink& sink;
};

Event eventOf(EventKind kind, const Job& job)
{
    auto event = Event();
    event.kind = kind;
    event.test = job.test;
    event.seed = job.seed;
    event.repeat = job.repeat;
    return event;
}
} // namespace

TestResult runJob(const Job& job,
                  const Catalogue& catalogue,
                  const Hosting::FormatManager& formats,
                  const EventSink& sink,
                  const Hosting::HostInfo& host,
                  const EditorSupport& editors)
{
    auto reporter = JobReporter {{}, sink};
    const auto start = std::chrono::steady_clock::now();
    reporter(eventOf(EventKind::started, job));

    auto finished = eventOf(EventKind::finished, job);
    const auto* test = findTest(catalogue, job.test);

    if (test == nullptr)
    {
        finished.status = Status::error;
        finished.text = "no test is named \"" + job.test + "\"";
    }
    else if (auto reason = reasonNotToRun(*test, job.plugin, job.options);
             !reason.empty())
    {
        finished.status = Status::skipped;
        finished.text = "skipped: " + reason;
    }
    else
    {
        // Made before the context, so destroyed after the plugin: whatever C
        // locale the plugin left is set back before the finished event, and the
        // next job, whichever plugin it loads, starts under this one.
        const auto locale = ScopedLocaleRestore();
        auto context =
            TestContext(formats,
                        host,
                        job.plugin,
                        job.options,
                        *test,
                        seedFor(job.seed, job.test, job.repeat),
                        [&reporter](const Event& event) { reporter(event); },
                        editors);

        try
        {
            test->run(context);
            finished.status =
                context.failures() > 0 ? Status::failed : Status::passed;

            if (context.expired())
            {
                finished.status = Status::failed;
                finished.text = "FAILED: made no progress for the timeout of "
                                + std::to_string(job.options.timeoutMs) + " ms";
            }
        }
        catch (const TestStopped& stopped)
        {
            finished.status = stopped.status;
            finished.text = (stopped.status == Status::skipped ? "skipped: " : "")
                            + stopped.reason;
        }
        catch (const std::exception& exception)
        {
            finished.status = Status::error;
            finished.text = std::string("the test threw: ") + exception.what();
        }
        catch (...)
        {
            finished.status = Status::error;
            finished.text = "the test threw";
        }

        // Unloads the plugin, inside the timing: a plugin's teardown is its own.
        context.unloadPlugin();
        finished.passes = context.passes();
        finished.failures = context.failures();
    }

    finished.durationMs = millisecondsSince(start);
    reporter(finished);
    return reporter.builder.result();
}

Vector<Job> planJobs(const Catalogue& catalogue,
                     const Vector<Hosting::PluginDescription>& plugins,
                     const Options& options)
{
    auto jobs = Vector<Job>();

    for (const auto& plugin: plugins)
        for (const auto& test: catalogue)
            if (reasonNotToRun(test, plugin, options).empty())
                for (auto repeat = 0; repeat < options.repeats; ++repeat)
                    jobs.add({.test = test.name,
                              .plugin = plugin,
                              .options = options,
                              .seed = options.seed,
                              .repeat = repeat});

    if (options.randomise)
    {
        // Fisher-Yates over the run's own sequence, so a seed replays its order.
        auto random = Random(seedFor(options.seed, "job order", 0));

        for (auto i = jobs.size() - 1; i > 0; --i)
            std::swap(jobs[i], jobs[random.nextInt(i + 1)]);
    }

    return jobs;
}

} // namespace MakeASound::Validator
