#pragma once

#include "Discovery.h"
#include "Session.h"
#include "ToolOptions.h"

#include <MakeASound/Hosting/FormatManager.h>
#include <MakeASound/Hosting/Scan/WorkerCommand.h>
#include <MakeASound/Hosting/Workers/WorkerPool.h>
#include <MakeASound/Validator/Editors.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// What `Stressor gui` shows and does, without a widget (plan.md, "UI (eacp
// only)", phase 4's R4 and R5): the scanned plugins and their filter, the one
// picked, the runs with their tests and logs, the progress and the status line.
// The window (Source/UI/) only draws this and forwards what the user does, so
// all of it is tested in MakeASoundTests with no display. A message-thread
// object: poll() moves the scans and the run on, and every change happens there.
namespace MakeASound::Stressor
{

// What the window lets the user set for a run: the strictness popup and the
// options menu. Everything else is the command line's default.
struct RunSettings
{
    int strictness = defaultStrictness;

    // 0 picks a fresh seed for each run.
    std::int64_t seed = 0;

    int repeats = 1;
    bool randomise = false;

    // How long one test may take, and one plugin's scan.
    int timeoutMs = 30000;

    // perTest or perPlugin: a run in process would stall the window, so
    // inProcess is run per test.
    RunMode mode = RunMode::perTest;

    int jobs = Hosting::defaultWorkerJobCount();
    bool skipGuiTests = false;

    // The only tests to run, by name (ToolOptions::tests). The window leaves
    // it empty, for every test; the tests of the model set it.
    Vector<std::string> tests;
};

// The options one run of `plugin` validates with: its scan target the one path,
// `settings` over the command line's defaults.
ToolOptions toolOptionsFor(const RunSettings& settings,
                           const Hosting::PluginDescription& plugin);

// "VST3", "AU", "CLAP" and the like.
std::string_view formatLabel(PluginFormat format) noexcept;

// "850 ms", "12.3 s", "2 min 05 s".
std::string durationText(std::int64_t ms);

// A seed as hex: "0x2026".
std::string seedText(std::int64_t seed);

// Whether every word of `filter` is in `plugin`'s name, vendor, format or
// version, in any case. An empty filter matches everything.
bool matchesFilter(const Hosting::PluginDescription& plugin, std::string_view filter);

// What Scan does with the plugins the database already holds.
enum class ScanKind
{
    // Scans only what is new or has changed since the database last saw it (by
    // each entry's stamp: a module's size and time, an Audio Unit's component
    // version), and drops what is no longer installed. A plugin that failed to
    // scan stays failed until it changes.
    incremental,

    // Clears the database first, then scans everything, failures included.
    force
};

// The scanned plugins, one row per class, filtered live.
class PluginList
{
public:
    // A new class, or a rescan of one listed (the same path and class id),
    // which replaces it in place.
    void add(const Hosting::PluginDescription& plugin);

    // Drops every class `which` picks, keeping the others' order.
    void removeIf(
        const std::function<bool(const Hosting::PluginDescription&)>& which);

    void clear();

    void setFilter(std::string text);
    const std::string& getFilter() const;

    // The rows shown: the plugins the filter matches, in the order found.
    int size() const;
    const Hosting::PluginDescription& operator[](int row) const;

    // The row showing `plugin`, or -1 when it is filtered out or not listed.
    int rowOf(const Hosting::PluginDescription& plugin) const;

    // Every plugin, the filter aside.
    const Vector<Hosting::PluginDescription>& all() const;

private:
    void refilter();

    Vector<Hosting::PluginDescription> plugins;
    Vector<int> shown;
    std::string filter;
};

enum class RunStatus
{
    running,
    passed,
    failed,
    cancelled
};

std::string_view toString(RunStatus status) noexcept;

// One test of a run, as Results lists it: running from its start, then its
// result.
struct TestRow
{
    std::string test;
    int repeat = 0;
    bool running = true;
    std::int64_t startedMs = 0;

    // Once it is known (running is false): status, duration, seed, messages.
    Validator::TestResult result;

    // "running", or the result's status.
    std::string statusText() const;

    // So far while running, then the result's.
    std::int64_t durationMs() const;
};

// One validation of one plugin: its Session, and what the window shows of it.
// Made and polled by GuiModel; never copied or moved, since the session's
// callbacks hold it.
class GuiRun
{
public:
    GuiRun(const Hosting::PluginDescription& plugin,
           ToolOptions options,
           const Validator::EditorSupport& editors);

    GuiRun(const GuiRun&) = delete;
    GuiRun& operator=(const GuiRun&) = delete;

    const Hosting::PluginDescription& plugin() const;
    RunStatus status() const;

    // Tests reported and planned (Session::done and total, once planned: the
    // plugin's own scan is not counted).
    int done() const;
    int total() const;

    // Wall clock so far, and in all once finished.
    std::int64_t durationMs() const;

    const Vector<TestRow>& tests() const;
    const Vector<std::string>& log() const;

    // The tests running now, the longest running first ("#2" after a repeat
    // past the first): several at once, one per worker.
    Vector<std::string> runningTests() const;

    // Bumped on every change, so a view redraws only when there is news.
    int revision() const;

    const Session& session() const;
    Session& session();

    // The command line that reruns `row`'s test alone, with this run's seed
    // and strictness; empty for a row that does not exist.
    std::string reproCommand(int row) const;

private:
    friend class GuiModel;

    void connect();
    TestRow& rowFor(std::string_view test, int repeat);
    void addResult(const Validator::TestResult& result);
    void syncSetupResults();
    void addLog(std::string line);

    Hosting::PluginDescription description;
    Session runSession;
    Vector<TestRow> rows;
    Vector<std::string> lines;
    std::int64_t startedMs = 0;
    std::int64_t finishedMs = 0;
    int changes = 0;

    // GuiModel has said in its status line that this run finished.
    bool announced = false;
};

class GuiModel
{
public:
    // `editors` is what the editor tests open editors with: the window passes
    // StressorEditors' editorSupport(), as the command line does.
    // `addFormats` fills formats() in place of addDefaultFormats(): the tests'
    // stub formats.
    explicit GuiModel(Validator::EditorSupport editors = {},
                      std::function<void(Hosting::FormatManager&)> addFormats = {});
    ~GuiModel();

    GuiModel(const GuiModel&) = delete;
    GuiModel& operator=(const GuiModel&) = delete;

    // The executable relaunched as validation workers, and the scan worker:
    // this binary unless set (the tests set the built Stressor).
    void setWorkerExecutable(std::string executable);
    void setScanWorkerCommand(Hosting::WorkerCommand command);

    const Hosting::FormatManager& formats() const;

    // Plugin selection (R4).

    // Scan workers at once, each scanning one target in a process of its own:
    // scanJobCount(), this machine's hardware concurrency, unless set.
    int scanJobs = scanJobCount();

    // The plugin database Scan reads and writes (a Hosting::PluginCache file):
    // `path`, or with none this app's own (Hosting::defaultPluginCachePath(),
    // Plugins.json under the user's application data). Loads it and lists what
    // it holds, so the last scan's plugins are there at launch, before any
    // scan. The window calls it once, at its start; a scan before that uses
    // the default path. False when there is no database there yet, or it does
    // not read, which lists nothing.
    bool loadCache(std::string path = {});
    const std::string& cachePath() const;

    // Scans the formats' default folders (an Audio Unit in the registry) into
    // the database, out of process with this binary as the worker, scanJobs at
    // a time (a Hosting::ScanSession): only what changed, or, forced,
    // everything after clearing the database. The list follows the database:
    // what each scan finds is added as it lands, and a class the database no
    // longer holds leaves the list at the end. A failure is logged. Replaces a
    // folder scan under way, and a sweep under way restarts.
    void scanDefaultFolders(ScanKind kind = ScanKind::incremental);

    // Scans one folder, every target in it, beside the database rather than
    // into it. Replaces a folder scan or a sweep under way.
    void scanFolder(const std::string& folder);

    // A plugin bundle (or Audio Unit identifier) opened, dropped or given on
    // the command line: scanned on its own, every class it holds listed, and
    // its first class selected once found. A folder is scanned as one. Runs
    // beside a folder scan; a second open replaces the first.
    void openPlugin(const std::string& path);

    void cancelScan();
    bool isScanning() const;

    const PluginList& plugins() const;
    void setFilter(std::string text);

    // A row of plugins(), or -1 for none.
    void selectPlugin(int row);
    int selectedPluginRow() const;
    const Hosting::PluginDescription* selectedPlugin() const;

    // Runs (R5).

    RunSettings settings;

    // settings.seed from what the user typed: empty for a fresh seed each run,
    // or a seed as parseSeed reads one ("0x2026", "8230"). False, the seed
    // left as it was and the status saying why, when it does not parse.
    bool setSeed(std::string_view text);

    // A line of the window's own log, which the status line shows too: what
    // the window did that the model did not see (a repro command copied).
    void addMessage(std::string line);

    // A plugin is selected and no run is running.
    bool canRun() const;

    // Starts a run of the selected plugin with `settings`, and selects it;
    // false (and the status says why) when canRun() is not.
    bool run();

    // Cancels the run under way: its tests not yet reported are skipped.
    void stop();
    bool isRunning() const;

    int numRuns() const;
    const GuiRun& getRun(int index) const;

    // A row of the runs list, or -1; a run starting selects itself.
    void selectRun(int index);
    int selectedRun() const;
    const GuiRun* currentRun() const;

    // A test row of the selected run, or -1.
    void selectTest(int row);
    int selectedTest() const;

    // The selected test's messages, or empty.
    Vector<std::string> selectedTestMessages() const;

    // reproCommand of the selected test of the selected run; empty for none.
    std::string reproCommand() const;

    // Whether rerunTest() can start: a test of the selected run is selected,
    // it names a test Stressor can run alone (not a "Scan" error), and no run
    // is running.
    bool canRerunTest() const;

    // Runs the selected test again, alone, as reproCommand() would: the same
    // plugin (class), test, seed, strictness, sample rates, block sizes, run
    // mode and timeout (reproOptionsFor). A new run, listed and selected like
    // any other; false (and the status says why) when canRerunTest() is not.
    bool rerunTest();

    // The selected run's JSON report at `jsonPath` and its JUnit XML beside
    // it (the same name, .xml), through writeReports. False when no finished
    // run is selected.
    bool saveReports(const std::string& jsonPath);

    // What the Log tab shows: the selected run's log, or with no run selected
    // the window's own (scans, their failures).
    const Vector<std::string>& logLines() const;
    const Vector<std::string>& appLog() const;

    // The bar: 0 to 1, and its caption ("Scanning…", "12 of 40 tests").
    double progress() const;
    std::string progressText() const;

    // The last thing that happened, for the status line.
    const std::string& statusText() const;

    // Moves the scans and the run on; every callback and change happens here.
    void poll();

    // Sleeps until poll() has something to do, at most `capMs`: for a loop
    // with no timer (the tests).
    void waitForActivity(int capMs);

    // Bumped on every change, the runs' included.
    int revision() const;

private:
    struct Impl;
    OwningPointer<Impl> impl;
};

} // namespace MakeASound::Stressor
