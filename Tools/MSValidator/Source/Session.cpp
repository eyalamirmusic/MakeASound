#include "Session.h"
#include "CommandLine.h"
#include "External.h"
#include "Scheduler.h"

#include <MakeASound/Hosting/Scan/ExecutablePath.h>
#include <MakeASound/Validator/MakeASoundValidator.h>

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <utility>

namespace MakeASound::MSValidator
{

namespace
{
namespace fs = std::filesystem;
namespace Strings = eacp::Strings;

using Validator::Status;
using Validator::TestResult;

std::int64_t nowMs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

// What a plugin that could not be validated at all reports, as one test.
TestResult setupError(std::string_view test, std::string message)
{
    auto result = TestResult();
    result.test = std::string(test);
    result.status = Status::error;
    result.messages.add(std::move(message));
    return result;
}

TestResult setupSkip(std::string_view test, std::string reason)
{
    auto result = setupError(test, std::move(reason));
    result.status = Status::skipped;
    return result;
}

TestResult unknownTargetError()
{
    return setupError("Scan",
                      "ERROR: no plugin format claims this, or nothing is there");
}

TestResult scanFailureError(const Hosting::ModuleScan& failure)
{
    const auto message = failure.error.empty()
                             ? std::string("the module holds no plugin")
                             : failure.error;

    return setupError("Scan", "ERROR: " + message);
}

Hosting::PluginDescription describeTarget(const std::string& target,
                                          PluginFormat format)
{
    auto description = Hosting::PluginDescription();
    description.format = format;
    description.path = target;
    description.classId = target;
    description.name = fs::path(target).filename().string();

    if (description.name.empty())
        description.name = target;

    return description;
}

std::string_view formatName(PluginFormat format)
{
    switch (format)
    {
        case PluginFormat::VST3:
            return "VST3";
        case PluginFormat::AU:
            return "AU";
        case PluginFormat::AUv3:
            return "AUv3";
        case PluginFormat::AAX:
            return "AAX";
        case PluginFormat::CLAP:
            return "CLAP";
        case PluginFormat::Standalone:
        case PluginFormat::Unknown:
            break;
    }

    return "?";
}

std::string fileStem(const Hosting::PluginDescription& plugin)
{
    const auto& name = plugin.name.empty() ? plugin.path : plugin.name;
    const auto label = name + " (" + std::string(formatName(plugin.format)) + ")";

    auto stem = eacp::Files::legalFileName(label);
    std::replace(stem.begin(), stem.end(), ' ', '-');
    return stem;
}

bool writeText(const std::string& path, const std::string& text)
{
    try
    {
        // Creates the parent folders too.
        eacp::Files::writeFile(eacp::FilePath(path), text);
        return true;
    }
    catch (const std::exception& exception)
    {
        eacp::Console::printError("MSValidator: could not write " + path + ": "
                                  + exception.what());
        return false;
    }
}

struct PlannedJob
{
    Hosting::PluginDescription plugin;
    std::string test;
    int repeat = 0;
};
} // namespace

std::string_view toString(SessionState state) noexcept
{
    switch (state)
    {
        case SessionState::idle:
            return "idle";
        case SessionState::scanning:
            return "scanning";
        case SessionState::planned:
            return "planned";
        case SessionState::running:
            return "running";
        case SessionState::finished:
            return "finished";
    }

    return "idle";
}

void writeReports(const Validator::RunReport& report, const ToolOptions& tool)
{
    if (!tool.junitXml.empty())
        writeText(tool.junitXml, Validator::toJUnitXml(report));

    if (!tool.jsonResults.empty())
    {
        auto json = std::string();

        if (report.plugins.size() == 1)
            json = Validator::toPluginvalJson(report, 0);
        else
        {
            json = "[\n";

            for (auto i = 0; i < report.plugins.size(); ++i)
                json += (i > 0 ? ",\n" : "") + Validator::toPluginvalJson(report, i);

            json += "\n]\n";
        }

        writeText(tool.jsonResults, json);
    }

    if (tool.outputDir.empty())
        return;

    for (auto i = 0; i < report.plugins.size(); ++i)
    {
        auto single = report;
        single.plugins = {report.plugins[i]};

        const auto stem =
            fs::path(tool.outputDir) / fileStem(report.plugins[i].plugin);

        writeText(stem.string() + ".txt", Validator::toTextLog(single));
        writeText(stem.string() + ".json", Validator::toPluginvalJson(report, i));
    }
}

struct Session::Impl
{
    Impl(Session& ownerToUse, ToolOptions optionsToUse, Validator::EditorSupport ed)
        : owner(ownerToUse)
        , tool(std::move(optionsToUse))
        , editors(std::move(ed))
        , catalogue(Validator::coreTests())
    {
        formats.addDefaultFormats();
    }

    ~Impl()
    {
        // The scheduler and the scanner first: their workers report into this.
        scheduler.reset();
        scanner.reset();
    }

    void start()
    {
        if (state != SessionState::idle)
            return;

        auto& options = tool.validation;
        const auto seedGiven = options.seed != 0;
        options.seed = Validator::resolveSeed(options.seed);

        if (tool.command.empty())
            tool.command = commandLineFor(tool);
        else if (!seedGiven)
            tool.command += " --random-seed "
                            + Strings::format(
                                "0x{:x}", static_cast<std::uint64_t>(options.seed));

        if (tool.paths.empty())
            problem = "nothing to validate";
        else
            problem = resolveTestNames(tool.tests);

        if (!problem.empty())
        {
            state = SessionState::finished;
            finishPending = true;
            return;
        }

        targets = expandTargets(formats, tool.paths);
        startedMs = nowMs();

        report.command = tool.command;
        report.startTime = Validator::currentTimestamp();
        report.options = options;

        scanner = EA::makeOwned<TargetScanner>(formats);

        if (scanCommand.has_value())
            scanner->setWorkerCommand(*scanCommand);

        scanner->onPluginFound = [this](const Hosting::PluginDescription& plugin)
        {
            if (isWanted(plugin) && owner.onPluginFound)
                owner.onPluginFound(plugin);
        };

        scanner->onScanFailed = [this](const Hosting::ModuleScan& failure)
        {
            if (owner.onScanFailed)
                owner.onScanFailed(describeTarget(failure.path, failure.format),
                                   scanFailureError(failure));
        };

        state = SessionState::scanning;
    }

    void poll()
    {
        switch (state)
        {
            case SessionState::idle:
                return;
            case SessionState::scanning:
                pollScanning();
                break;
            case SessionState::planned:
                startRunning();
                break;
            case SessionState::running:
                pollRunning();
                break;
            case SessionState::finished:
                if (finishPending)
                {
                    finishPending = false;

                    if (owner.onFinished)
                        owner.onFinished();
                }
                return;
        }
    }

    void pollScanning()
    {
        if (!scanStarted)
        {
            scanStarted = true;

            for (const auto& unknown: targets.unknown)
                if (owner.onScanFailed)
                    owner.onScanFailed(
                        describeTarget(unknown, PluginFormat::Unknown),
                        unknownTargetError());

            if (!cancelled)
                scanner->start(targets.hostable,
                               tool.mode == RunMode::inProcess,
                               tool.jobs,
                               tool.validation.timeoutMs);
        }

        if (cancelled && !scanStopped)
        {
            scanStopped = true;
            scanner->cancel();
        }

        scanner->poll();

        if (scanner->isRunning())
            return;

        if (cancelled)
            finish();
        else
            plan();
    }

    void plan()
    {
        const auto& options = tool.validation;
        auto discovered = scanner->result();

        if (!onlyClass.empty())
        {
            auto wanted = Vector<Hosting::PluginDescription>();

            for (const auto& plugin: discovered.plugins)
                if (isWanted(plugin))
                    wanted.add(plugin);

            discovered.plugins = std::move(wanted);
        }

        plugins = discovered.plugins;

        // Every plugin's report made up front, so they list in the order found.
        for (const auto& plugin: discovered.plugins)
            report.reportFor(plugin);

        for (const auto& unknown: targets.unknown)
            report.reportFor(describeTarget(unknown, PluginFormat::Unknown))
                .results.add(unknownTargetError());

        for (const auto& failure: discovered.failures)
            report.reportFor(describeTarget(failure.path, failure.format))
                .results.add(scanFailureError(failure));

        // --tests limits what is planned; the scheduler keeps the whole
        // catalogue, which it only looks tests up in.
        auto planned = Validator::Catalogue();

        for (const auto& test: catalogue)
            if (isSelected(tool, test.name))
                planned.add(test);

        const auto jobs = Validator::planJobs(planned, discovered.plugins, options);

        for (const auto& job: jobs)
            expect(job.plugin, job.test, job.repeat);

        testJobCount = jobs.size();

        settings.mode = tool.mode;
        settings.jobs = tool.jobs;
        settings.maxPerPlugin = tool.maxPerPlugin;
        settings.failFast = tool.failFast;
        settings.timeoutMs = options.timeoutMs;
        settings.executable =
            executable.empty() ? Hosting::currentExecutablePath() : executable;
        settings.aaxTools = tool.aaxTools;
        settings.vst3Validator = vst3ValidatorExecutable().value_or("");
        settings.strictness = options.strictness;
        settings.verbose = options.verbose;
        settings.editors = editors;

        scheduler = EA::makeOwned<Scheduler>(formats, catalogue, settings);
        scheduler->addJobs(jobs);
        connectScheduler();

        // Steinberg's validator, where pluginval runs it: over every VST3 at
        // strictness 5 and up, unless disabled by name. A build without the
        // validator beside it reports the test as skipped.
        if (tool.externals.vst3Validator && options.strictness >= vst3ValidatorLevel
            && !Validator::isDisabled(options, vst3ValidatorTestName)
            && isSelected(tool, vst3ValidatorTestName))
        {
            for (const auto& plugin: discovered.plugins)
            {
                if (plugin.format != PluginFormat::VST3)
                    continue;

                if (settings.vst3Validator.empty())
                    report.reportFor(plugin).results.add(
                        setupSkip(vst3ValidatorTestName,
                                  "skipped: this MSValidator has no VST 3 validator "
                                  "(vst3validator) beside it"));
                else
                {
                    scheduler->addVST3Validator(plugin, options.seed);
                    ++externalJobCount;

                    if (vst3ValidatorJob(plugin,
                                         settings.vst3Validator,
                                         settings.strictness,
                                         settings.verbose,
                                         settings.externalTimeoutMs)
                            .has_value())
                        expect(plugin, vst3ValidatorTestName, 0);
                }
            }
        }

        if (tool.externals.auval && isSelected(tool, auvalTestName))
        {
            for (const auto& plugin: discovered.plugins)
            {
                if (plugin.format == PluginFormat::AU)
                {
                    scheduler->addAuval(plugin, options.seed);
                    ++externalJobCount;

                    if (auvalJob(plugin, settings.externalTimeoutMs).has_value())
                        expect(plugin, auvalTestName, 0);
                }
            }
        }

        for (const auto& bundle: targets.aaxBundles)
        {
            const auto plugin = describeAAXBundle(bundle);
            auto& aaxReport = report.reportFor(plugin);

            if (!tool.externals.aaxval || !isSelected(tool, aaxvalTestName))
                aaxReport.results.add(
                    setupSkip(aaxvalTestName, "skipped: aaxval is not selected"));
            else if (tool.aaxTools.empty())
                aaxReport.results.add(setupSkip(
                    aaxvalTestName,
                    "skipped: aaxval needs your AAX Validator folder (--aax-tools)"));
            else
            {
                scheduler->addAAXVal(plugin, options.seed);
                ++externalJobCount;
                expect(plugin, aaxvalTestName, 0);
            }
        }

        state = SessionState::planned;

        if (owner.onPlanned)
            owner.onPlanned();
    }

    bool isWanted(const Hosting::PluginDescription& plugin) const
    {
        return onlyClass.empty() || plugin.classId == onlyClass;
    }

    void expect(const Hosting::PluginDescription& plugin,
                std::string_view test,
                int repeat)
    {
        expected.add(PlannedJob {
            .plugin = plugin, .test = std::string(test), .repeat = repeat});
    }

    void connectScheduler()
    {
        scheduler->onResult = [this](const Hosting::PluginDescription& plugin,
                                     const TestResult& result)
        { record(plugin, result); };

        scheduler->onWarning =
            [this](const Hosting::PluginDescription& plugin, const std::string& text)
        {
            ++warningCount;
            report.reportFor(plugin).warnings.add(text);

            if (owner.onWarning)
                owner.onWarning(plugin, text);
        };

        scheduler->onEvent = [this](const Hosting::PluginDescription& plugin,
                                    const Validator::Event& event)
        {
            if (event.kind == Validator::EventKind::started)
            {
                if (owner.onJobStarted)
                    owner.onJobStarted(plugin, event);
            }
            else if (event.kind == Validator::EventKind::log
                     || event.kind == Validator::EventKind::failure)
            {
                if (owner.onLog)
                    owner.onLog(plugin, event.text, LogSource::test);
            }
        };

        scheduler->onWorkerOutput =
            [this](const Hosting::PluginDescription& plugin, std::string_view text)
        {
            if (owner.onLog)
                owner.onLog(plugin, text, LogSource::output);
        };
    }

    // A job's result: into the report, the plugin's span and the progress.
    void record(const Hosting::PluginDescription& plugin, const TestResult& result)
    {
        // Each plugin's wall clock, from its first job's start to its last
        // one's end.
        const auto now = nowMs();
        auto& span = spans.try_emplace(pluginKey(plugin), now, now).first->second;
        span.first = std::min(span.first, now - result.durationMs);
        span.second = now;

        ++doneCount;

        report.reportFor(plugin).results.add(result);

        if (owner.onResult)
            owner.onResult(plugin, result);
    }

    void startRunning()
    {
        if (cancelled)
        {
            // Before its start(), the scheduler reports every queued job as
            // skipped and finishes at once.
            cancelScheduler();
            finish();
            return;
        }

        state = SessionState::running;
        scheduler->start();
    }

    void pollRunning()
    {
        if (scheduler != nullptr)
        {
            // A cancel() from outside poll(), then one from a callback of this
            // poll(): each reaches the scheduler outside its poll(), so its
            // skipped results fire from here.
            applyPendingCancel();
            scheduler->poll();
            applyPendingCancel();
        }

        if (scheduler == nullptr || scheduler->isFinished())
            finish();
    }

    void applyPendingCancel()
    {
        if (!cancelPending)
            return;

        cancelPending = false;
        cancelScheduler();
    }

    // The one place a cancel reaches the scheduler, which stops its workers
    // and reports every job not yet settled as skipped with the reason,
    // through onResult; pollRunning() finishes once it says it has.
    void cancelScheduler()
    {
        if (scheduler != nullptr)
            scheduler->cancel(cancelReason);
    }

    void finish()
    {
        for (auto& plugin: report.plugins)
        {
            const auto found = spans.find(pluginKey(plugin.plugin));

            if (found != spans.end())
                plugin.durationMs = found->second.second - found->second.first;
        }

        if (scheduler != nullptr)
        {
            launched = scheduler->workersLaunched();
            peak = scheduler->peakWorkers();
        }

        report.durationMs = nowMs() - startedMs;
        writeReports(report, tool);

        state = SessionState::finished;

        if (owner.onFinished)
            owner.onFinished();
    }

    void cancel(std::string reason)
    {
        if (state == SessionState::finished || cancelled)
            return;

        cancelled = true;
        cancelReason = std::move(reason);

        if (state == SessionState::idle)
        {
            state = SessionState::finished;
            finishPending = true;
            return;
        }

        // Scanning and planned look at `cancelled` in their next poll().
        if (state == SessionState::running)
            cancelPending = true;
    }

    void waitForActivity(int capMs)
    {
        switch (state)
        {
            case SessionState::scanning:
                if (scanStarted && !cancelled)
                    scanner->waitForActivity(capMs);
                return;
            case SessionState::running:
                if (scheduler != nullptr && !cancelPending)
                    scheduler->waitForActivity(capMs);
                return;
            case SessionState::idle:
            case SessionState::planned:
            case SessionState::finished:
                return;
        }
    }

    Validator::Summary summary() const
    {
        auto total = Validator::Summary();

        for (const auto& plugin: report.plugins)
        {
            const auto counts = Validator::summarise(plugin.results);
            total.tests += counts.tests;
            total.passed += counts.passed;
            total.failed += counts.failed;
            total.errors += counts.errors;
            total.skipped += counts.skipped;
        }

        return total;
    }

    Session& owner;
    ToolOptions tool;
    Validator::EditorSupport editors;

    // Before the scheduler and the scanner, which refer to them.
    Hosting::FormatManager formats;
    Validator::Catalogue catalogue;
    SchedulerSettings settings;

    std::string executable;
    std::optional<Hosting::WorkerCommand> scanCommand;
    std::string onlyClass;

    SessionState state = SessionState::idle;
    std::string problem;
    bool finishPending = false;

    bool cancelled = false;
    bool cancelPending = false;
    std::string cancelReason;

    Targets targets;
    OwningPointer<TargetScanner> scanner;
    bool scanStarted = false;
    bool scanStopped = false;
    Vector<Hosting::PluginDescription> plugins;

    Validator::RunReport report;
    std::int64_t startedMs = 0;

    OwningPointer<Scheduler> scheduler;
    Vector<PlannedJob> expected;
    int testJobCount = 0;
    int externalJobCount = 0;
    int doneCount = 0;
    int warningCount = 0;
    int launched = 0;
    int peak = 0;

    std::map<std::string, std::pair<std::int64_t, std::int64_t>> spans;
};

Session::Session(ToolOptions options, Validator::EditorSupport editors)
    : impl(EA::makeOwned<Impl>(*this, std::move(options), std::move(editors)))
{
}

Session::~Session() = default;

void Session::setWorkerExecutable(std::string executable)
{
    impl->executable = std::move(executable);
}

void Session::setScanWorkerCommand(Hosting::WorkerCommand command)
{
    impl->scanCommand = std::move(command);
}

void Session::limitToClass(std::string classId)
{
    impl->onlyClass = std::move(classId);
}

void Session::start()
{
    impl->start();
}

void Session::poll()
{
    impl->poll();
}

void Session::waitForActivity(int capMs)
{
    impl->waitForActivity(capMs);
}

void Session::cancel(std::string reason)
{
    impl->cancel(std::move(reason));
}

SessionState Session::state() const
{
    return impl->state;
}

bool Session::isFinished() const
{
    return impl->state == SessionState::finished;
}

bool Session::wasCancelled() const
{
    return impl->cancelled;
}

const std::string& Session::problem() const
{
    return impl->problem;
}

const ToolOptions& Session::options() const
{
    return impl->tool;
}

const Vector<Hosting::PluginDescription>& Session::plugins() const
{
    if (impl->state == SessionState::scanning && impl->scanner != nullptr)
        return impl->scanner->result().plugins;

    return impl->plugins;
}

const Validator::RunReport& Session::report() const
{
    return impl->report;
}

int Session::testJobs() const
{
    return impl->testJobCount;
}

int Session::externalJobs() const
{
    return impl->externalJobCount;
}

int Session::done() const
{
    if (impl->state == SessionState::scanning && impl->scanner != nullptr)
        return impl->scanner->completed();

    return impl->doneCount;
}

int Session::total() const
{
    if (impl->state == SessionState::scanning && impl->scanner != nullptr)
        return impl->scanner->total();

    return impl->expected.size();
}

Validator::Summary Session::summary() const
{
    return impl->summary();
}

int Session::warnings() const
{
    return impl->warningCount;
}

int Session::workersLaunched() const
{
    if (impl->scheduler != nullptr)
        return impl->scheduler->workersLaunched();

    return impl->launched;
}

int Session::peakWorkers() const
{
    if (impl->scheduler != nullptr)
        return impl->scheduler->peakWorkers();

    return impl->peak;
}

} // namespace MakeASound::MSValidator
