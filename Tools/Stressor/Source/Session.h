#pragma once

#include "Discovery.h"
#include "Scheduler.h"
#include "ToolOptions.h"

#include <MakeASound/Hosting/Scan/WorkerCommand.h>
#include <MakeASound/Validator/Editors.h>
#include <MakeASound/Validator/Report.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace MakeASound::Stressor
{

enum class SessionState
{
    idle, // made, not started
    scanning, // the targets are being scanned for their plugins
    planned, // every job is known, none started
    running, // the jobs run
    finished // done, cancelled, or never started for a setup problem
};

std::string_view toString(SessionState state) noexcept;

// Where a log line came from: the test's own log (its log and failure events),
// or what the plugin printed to its worker's stdout.
enum class LogSource
{
    test,
    output
};

// One validation run, from ToolOptions to reports: what the command line and
// the GUI both drive. A plain message-thread object like the Scheduler it owns:
// start() sets it going, poll() (from a loop, or a GUI's timer) moves it on, and
// every callback fires from poll() on the calling thread.
//
//   idle -> scanning -> planned -> running -> finished
//
// Scanning expands the paths (expandTargets) and scans the hostable ones
// (TargetScanner, this binary as the scan worker). Planning records a target
// nothing claims and a scan that failed as a "Scan" error, plans the core
// tests' jobs (planJobs, limited to ToolOptions::tests), queues the external
// validators that apply and records as skipped the ones that cannot run. The
// next poll() starts the jobs; the one after the last result writes the
// reports and finishes. cancel() goes to finished from any state.
//
// The session owns its FormatManager (the default formats), its Scheduler and
// its RunReport.
class Session
{
public:
    // `options.validation.seed` 0 is resolved at start(), and an empty
    // `options.command` becomes commandLineFor(options) with the seed resolved.
    // `editors` is what the editor tests open editors with in in-process mode.
    explicit Session(ToolOptions options, Validator::EditorSupport editors = {});
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Before start(): the executable relaunched as validation workers (this
    // one by default), and the scan worker
    // (ScanProtocol::defaultWorkerCommand() by default).
    void setWorkerExecutable(std::string executable);
    void setScanWorkerCommand(Hosting::WorkerCommand command);

    // Before start(): of the classes the scan finds, only the one with this
    // class id is validated (the GUI's one plugin per run, picked from a module
    // that may hold several). The others are neither reported found nor
    // planned. Empty, the default, validates every class.
    void limitToClass(std::string classId);

    // Leaves idle for scanning; fires nothing itself. A setup problem (no
    // path, a --tests name that names no test) finishes the session at once
    // with problem() set; nothing is scanned and no report written.
    void start();

    void poll();

    // Sleeps until poll() has something to do, at most `capMs`.
    void waitForActivity(int capMs);

    // Stops the run from any state: a scan stops where it is, and jobs not
    // reported yet are reported as skipped with `reason`. Callable from a
    // callback; it takes effect when the poll() under way returns. The reports
    // are written all the same.
    void cancel(std::string reason = std::string(cancelledReason));

    SessionState state() const;
    bool isFinished() const;
    bool wasCancelled() const;

    // Why the session finished without running, or empty.
    const std::string& problem() const;

    // With the seed resolved and the command filled in, from start().
    const ToolOptions& options() const;

    // The plugins found so far, in the order of the targets.
    const Vector<Hosting::PluginDescription>& plugins() const;

    // Everything so far: setup results from planned, each job's result as it
    // lands, the durations once finished.
    const Validator::RunReport& report() const;

    // From planned: the core tests' jobs and the external validators queued.
    int testJobs() const;
    int externalJobs() const;

    // Jobs reported, and jobs in all (testJobs() + externalJobs()); setup
    // results count in neither. While scanning, targets scanned and targets.
    int done() const;
    int total() const;

    // Over every result in the report, setup results included.
    Validator::Summary summary() const;

    // Warnings reported (onWarning), which fail nothing.
    int warnings() const;

    // Worker processes launched, and the most at once (Scheduler's).
    int workersLaunched() const;
    int peakWorkers() const;

    // A class found by the scan.
    std::function<void(const Hosting::PluginDescription&)> onPluginFound;

    // A target nothing claims, or one whose scan failed: its description and
    // the "Scan" error it is reported with.
    std::function<void(const Hosting::PluginDescription&,
                       const Validator::TestResult&)>
        onScanFailed;

    // Every job is planned, and the setup results (scan errors, skipped
    // externals) are in the report: from the poll() that enters planned.
    std::function<void()> onPlanned;

    // A job began (its `started` event; an external validator's is the
    // scheduler's, when its process launches).
    std::function<void(const Hosting::PluginDescription&, const Validator::Event&)>
        onJobStarted;

    // A job's result, the moment it is known.
    std::function<void(const Hosting::PluginDescription&,
                       const Validator::TestResult&)>
        onResult;

    // A line of a job's log, or of what its plugin printed.
    std::function<void(
        const Hosting::PluginDescription&, std::string_view, LogSource)>
        onLog;

    // Something wrong with a plugin outside its tests (Scheduler::onWarning).
    std::function<void(const Hosting::PluginDescription&, const std::string&)>
        onWarning;

    // The reports are written: from the poll() that enters finished (for a
    // setup problem or a cancel before start(), the first poll() after).
    std::function<void()> onFinished;

private:
    struct Impl;
    OwningPointer<Impl> impl;
};

// The reports `tool` asks for (--junit-xml, --json-results, --output-dir), each
// failure to write one said on stderr.
void writeReports(const Validator::RunReport& report, const ToolOptions& tool);

} // namespace MakeASound::Stressor
