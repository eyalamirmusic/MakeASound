#include "GuiModel.h"
#include "CommandLine.h"

#include <MakeASound/Hosting/Scan/ScanSession.h>

#include <ScanProtocol/ScanWorker.h>

#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <unordered_set>
#include <utility>

namespace MakeASound::Stressor
{

// Named, and never brought in with a using-directive: a unity batch puts this
// beside Session.cpp and App.cpp, whose anonymous helpers have the same names.
namespace GuiModelHelpers
{
std::int64_t steadyNowMs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

// A path as the formats spell targets: no trailing separator (a picked bundle
// may come with one).
std::string trimmedPath(std::string path)
{
    while (path.size() > 1 && (path.back() == '/' || path.back() == '\\'))
        path.pop_back();

    return path;
}

bool samePlugin(const Hosting::PluginDescription& a,
                const Hosting::PluginDescription& b)
{
    return a.path == b.path && a.classId == b.classId;
}

std::string label(const Hosting::PluginDescription& plugin)
{
    return plugin.name + " (" + std::string(formatLabel(plugin.format)) + ")";
}

std::string scanFailureText(const Hosting::ModuleScan& scan)
{
    if (scan.crashed)
        return "Scan crashed: " + scan.path
               + (scan.error.empty() ? std::string() : ": " + scan.error);

    if (scan.error.empty())
        return "Scan found no plugin in " + scan.path;

    return "Scan failed: " + scan.path + ": " + scan.error;
}

std::string summaryText(const Validator::Summary& summary)
{
    auto text = eacp::Strings::format("{} passed, {} failed, {} errors",
                                      summary.passed,
                                      summary.failed,
                                      summary.errors);

    if (summary.skipped > 0)
        text += eacp::Strings::format(", {} skipped", summary.skipped);

    return text;
}

// A class's identity in the list: its module and class id.
std::string pluginKey(const Hosting::PluginDescription& plugin)
{
    return plugin.path + '\n' + plugin.classId;
}

std::string capitalised(std::string text)
{
    if (!text.empty())
        text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));

    return text;
}
} // namespace GuiModelHelpers

ToolOptions toolOptionsFor(const RunSettings& settings,
                           const Hosting::PluginDescription& plugin)
{
    auto options = ToolOptions();
    auto& validation = options.validation;

    validation.strictness = std::clamp(settings.strictness, 1, 10);
    validation.seed = settings.seed;
    validation.repeats = std::max(1, settings.repeats);
    validation.randomise = settings.randomise;
    validation.timeoutMs = std::max(1000, settings.timeoutMs);
    validation.skipGuiTests = settings.skipGuiTests;

    options.paths = {plugin.path};
    options.mode =
        settings.mode == RunMode::inProcess ? RunMode::perTest : settings.mode;
    options.jobs = std::max(1, settings.jobs);
    options.tests = settings.tests;
    return options;
}

std::string_view formatLabel(PluginFormat format) noexcept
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
            return "Standalone";
        case PluginFormat::Unknown:
            break;
    }

    return "?";
}

std::string durationText(std::int64_t ms)
{
    ms = std::max<std::int64_t>(0, ms);

    if (ms < 1000)
        return eacp::Strings::format("{} ms", ms);

    if (ms < 60000)
        return eacp::Strings::format("{:.1f} s", static_cast<double>(ms) / 1000.0);

    const auto seconds = ms / 1000;
    return eacp::Strings::format("{} min {:02} s", seconds / 60, seconds % 60);
}

std::string seedText(std::int64_t seed)
{
    return eacp::Strings::format("0x{:x}", static_cast<std::uint64_t>(seed));
}

bool matchesFilter(const Hosting::PluginDescription& plugin, std::string_view filter)
{
    const auto haystack = eacp::Strings::toLower(
        plugin.name + " " + plugin.vendor + " "
        + std::string(formatLabel(plugin.format)) + " " + plugin.version);

    for (const auto& word: splitList(eacp::Strings::toLower(filter), ' '))
        if (haystack.find(word) == std::string::npos)
            return false;

    return true;
}

// PluginList

void PluginList::add(const Hosting::PluginDescription& plugin)
{
    for (auto& listed: plugins)
    {
        if (GuiModelHelpers::samePlugin(listed, plugin))
        {
            listed = plugin;
            refilter();
            return;
        }
    }

    // A new class is the last row, or none: no need to refilter the rest.
    plugins.add(plugin);

    if (matchesFilter(plugin, filter))
        shown.add(plugins.size() - 1);
}

void PluginList::removeIf(
    const std::function<bool(const Hosting::PluginDescription&)>& which)
{
    if (plugins.eraseIf(which))
        refilter();
}

void PluginList::clear()
{
    plugins.clear();
    refilter();
}

void PluginList::setFilter(std::string text)
{
    filter = std::move(text);
    refilter();
}

const std::string& PluginList::getFilter() const
{
    return filter;
}

int PluginList::size() const
{
    return shown.size();
}

const Hosting::PluginDescription& PluginList::operator[](int row) const
{
    return plugins[shown[row]];
}

int PluginList::rowOf(const Hosting::PluginDescription& plugin) const
{
    for (auto row = 0; row < shown.size(); ++row)
        if (GuiModelHelpers::samePlugin(plugins[shown[row]], plugin))
            return row;

    return -1;
}

const Vector<Hosting::PluginDescription>& PluginList::all() const
{
    return plugins;
}

void PluginList::refilter()
{
    shown.clear();

    for (auto i = 0; i < plugins.size(); ++i)
        if (matchesFilter(plugins[i], filter))
            shown.add(i);
}

std::string_view toString(RunStatus status) noexcept
{
    switch (status)
    {
        case RunStatus::running:
            return "running";
        case RunStatus::passed:
            return "passed";
        case RunStatus::failed:
            return "failed";
        case RunStatus::cancelled:
            return "cancelled";
    }

    return "?";
}

std::string TestRow::statusText() const
{
    if (running)
        return "running";

    return std::string(Validator::toString(result.status));
}

std::int64_t TestRow::durationMs() const
{
    if (running)
        return GuiModelHelpers::steadyNowMs() - startedMs;

    return result.durationMs;
}

// GuiRun

GuiRun::GuiRun(const Hosting::PluginDescription& plugin,
               ToolOptions options,
               const Validator::EditorSupport& editors)
    : description(plugin)
    , runSession(std::move(options), editors)
    , startedMs(GuiModelHelpers::steadyNowMs())
{
    runSession.limitToClass(plugin.classId);
    connect();
}

const Hosting::PluginDescription& GuiRun::plugin() const
{
    return description;
}

RunStatus GuiRun::status() const
{
    if (!runSession.isFinished())
        return RunStatus::running;

    if (runSession.wasCancelled())
        return RunStatus::cancelled;

    const auto summary = runSession.summary();

    if (!runSession.problem().empty() || summary.failed > 0 || summary.errors > 0)
        return RunStatus::failed;

    return RunStatus::passed;
}

int GuiRun::done() const
{
    if (runSession.state() == SessionState::idle
        || runSession.state() == SessionState::scanning)
        return 0;

    return runSession.done();
}

int GuiRun::total() const
{
    if (runSession.state() == SessionState::idle
        || runSession.state() == SessionState::scanning)
        return 0;

    return runSession.total();
}

std::int64_t GuiRun::durationMs() const
{
    if (runSession.isFinished() && finishedMs > 0)
        return finishedMs - startedMs;

    return GuiModelHelpers::steadyNowMs() - startedMs;
}

const Vector<TestRow>& GuiRun::tests() const
{
    return rows;
}

const Vector<std::string>& GuiRun::log() const
{
    return lines;
}

Vector<std::string> GuiRun::runningTests() const
{
    auto running = Vector<const TestRow*>();

    for (const auto& row: rows)
        if (row.running)
            running.add(&row);

    std::stable_sort(running.begin(),
                     running.end(),
                     [](const TestRow* a, const TestRow* b)
                     { return a->startedMs < b->startedMs; });

    auto names = Vector<std::string>();

    for (const auto* row: running)
        names.add(row->repeat > 0
                      ? row->test + " #" + std::to_string(row->repeat + 1)
                      : row->test);

    return names;
}

int GuiRun::revision() const
{
    return changes;
}

const Session& GuiRun::session() const
{
    return runSession;
}

Session& GuiRun::session()
{
    return runSession;
}

std::string GuiRun::reproCommand(int row) const
{
    if (row < 0 || row >= rows.size())
        return {};

    return reproCommandFor(runSession.options(), description, rows[row].test);
}

void GuiRun::connect()
{
    runSession.onPlanned = [this]
    {
        syncSetupResults();

        const auto& validation = runSession.options().validation;
        addLog(eacp::Strings::format("Planned {} tests at strictness {}, seed {}",
                                     runSession.total(),
                                     validation.strictness,
                                     seedText(validation.seed)));
    };

    runSession.onJobStarted =
        [this](const Hosting::PluginDescription&, const Validator::Event& event)
    {
        auto& row = rowFor(event.test, event.repeat);
        row.running = true;
        row.startedMs = GuiModelHelpers::steadyNowMs();
        addLog("Started " + event.test);
    };

    runSession.onResult =
        [this](const Hosting::PluginDescription&, const Validator::TestResult& result)
    {
        addResult(result);

        auto line = result.test + ": " + std::string(toString(result.status));

        if (result.status != Validator::Status::skipped)
            line += " (" + durationText(result.durationMs) + ")";
        else if (!result.messages.empty())
            line += " (" + result.messages.back() + ")";

        addLog(std::move(line));
    };

    runSession.onScanFailed =
        [this](const Hosting::PluginDescription&, const Validator::TestResult& result)
    {
        addResult(result);

        for (const auto& message: result.messages)
            addLog(message);
    };

    runSession.onLog = [this](const Hosting::PluginDescription&,
                              std::string_view text,
                              LogSource source)
    {
        if (source == LogSource::output)
            addLog("[output] " + std::string(text));
        else
            addLog("    " + std::string(text));
    };

    runSession.onWarning =
        [this](const Hosting::PluginDescription&, const std::string& text)
    { addLog("WARNING: " + text); };

    runSession.onFinished = [this]
    {
        finishedMs = GuiModelHelpers::steadyNowMs();
        syncSetupResults();

        if (!runSession.problem().empty())
            addLog("Not run: " + runSession.problem());

        addLog("Finished, " + std::string(toString(status())) + ": "
               + GuiModelHelpers::summaryText(runSession.summary()) + " in "
               + durationText(durationMs()));
    };
}

TestRow& GuiRun::rowFor(std::string_view test, int repeat)
{
    for (auto& row: rows)
        if (row.test == test && row.repeat == repeat)
            return row;

    auto& row = rows.create();
    row.test = std::string(test);
    row.repeat = repeat;
    row.startedMs = GuiModelHelpers::steadyNowMs();
    return row;
}

void GuiRun::addResult(const Validator::TestResult& result)
{
    auto& row = rowFor(result.test, result.repeat);
    row.running = false;
    row.result = result;
    ++changes;
}

// The results the session puts in the report with no callback: the external
// validators it skips while planning.
void GuiRun::syncSetupResults()
{
    for (const auto& plugin: runSession.report().plugins)
    {
        for (const auto& result: plugin.results)
        {
            auto listed = false;

            for (const auto& row: rows)
                listed = listed
                         || (row.test == result.test && row.repeat == result.repeat);

            if (!listed)
                addResult(result);
        }
    }
}

void GuiRun::addLog(std::string line)
{
    lines.add(std::move(line));
    ++changes;
}

// GuiModel

struct GuiModel::Impl
{
    Impl(Validator::EditorSupport editorsToUse,
         const std::function<void(Hosting::FormatManager&)>& addFormats)
        : editors(std::move(editorsToUse))
    {
        if (addFormats)
            addFormats(formats);
        else
            formats.addDefaultFormats();

        connect(folderScanner, false);
        connect(openScanner, true);
    }

    ~Impl()
    {
        // The runs first: their workers report into them.
        runs.clear();

        // A sweep closed part way saves what it scanned, and tells nobody.
        if (sweep != nullptr)
        {
            sweep->onStarted = {};
            sweep->onTargetFinished = {};
            sweep->onFinished = {};
            sweep->cancel();
        }
    }

    const std::string& databasePath()
    {
        if (cachePath.empty())
            cachePath = Hosting::defaultPluginCachePath();

        return cachePath;
    }

    // The list as the database says: the classes it listed and no longer
    // holds leave, its classes are added or replaced in place, and what a
    // folder scan or an open listed beside it stays.
    void listDatabase(const Vector<Hosting::PluginDescription>& held)
    {
        auto keys = std::unordered_set<std::string>();

        for (const auto& plugin: held)
            keys.insert(GuiModelHelpers::pluginKey(plugin));

        list.removeIf(
            [&](const Hosting::PluginDescription& plugin)
            {
                const auto key = GuiModelHelpers::pluginKey(plugin);
                return fromDatabase.count(key) != 0 && keys.count(key) == 0;
            });

        for (const auto& plugin: held)
            list.add(plugin);

        fromDatabase = std::move(keys);
        ++changes;
    }

    void startSweep(ScanKind kind, int jobs, int timeoutMs)
    {
        // A sweep under way stops first, saving what it scanned.
        if (sweep != nullptr && sweep->isRunning())
            sweep->cancel();

        auto options = Hosting::ScanSessionOptions();
        options.cachePath = databasePath();
        options.forceRescan = kind == ScanKind::force;
        options.jobs = std::max(1, jobs);
        options.timeoutMs = std::max(1000, timeoutMs);
        options.worker = workerCommand.has_value()
                             ? *workerCommand
                             : ScanProtocol::defaultWorkerCommand();

        sweep = EA::makeOwned<Hosting::ScanSession>(formats, std::move(options));
        sweepDone = 0;
        sweepTotal = 0;

        sweep->onStarted = [this, kind](const Hosting::ScanSessionPlan& plan)
        {
            sweepTotal = plan.toScan;

            // Forced, the database is gone: so are its classes.
            if (kind == ScanKind::force)
                listDatabase({});

            if (plan.couldNotRemoveDatabase)
                say("Could not delete the plugin database at " + plan.cachePath
                    + ": it is overwritten when the scan ends");

            say(eacp::Strings::format(
                "{}: {} targets found, {} unchanged, {} to scan, {} at a time",
                kind == ScanKind::force ? "Force scan" : "Scan",
                plan.found,
                plan.cached,
                plan.toScan,
                plan.jobs));
        };

        sweep->onTargetFinished =
            [this](int index, int, const Hosting::ModuleScan& scan)
        {
            sweepDone = index;

            if (!scan.error.empty() || scan.crashed || scan.classes.empty())
            {
                say(GuiModelHelpers::scanFailureText(scan));
                return;
            }

            for (const auto& plugin: scan.classes)
            {
                list.add(plugin);
                fromDatabase.insert(GuiModelHelpers::pluginKey(plugin));
                say("Found " + GuiModelHelpers::label(plugin));
            }
        };

        sweep->onFinished = [this](const Hosting::ScanSessionSummary& summary)
        {
            const auto held = sweep->cache().plugins();
            listDatabase(held);

            if (!summary.saved)
                say("Could not save the plugin database at " + summary.cachePath);

            say(eacp::Strings::format(
                "{}: {} scanned ({} failed, {} crashed) in {}; the database "
                "holds {} plugins",
                summary.cancelled ? "Scan stopped" : "Scan finished",
                summary.scanned,
                summary.failed,
                summary.crashed,
                durationText(summary.elapsedMs),
                held.size()));
        };

        // A sweep the database answers whole finishes in here.
        sweep->start();
    }

    bool isSweeping() const { return sweep != nullptr && sweep->isRunning(); }

    void connect(TargetScanner& scanner, bool selects)
    {
        scanner.onPluginFound =
            [this, selects](const Hosting::PluginDescription& plugin)
        {
            list.add(plugin);

            if (selects && plugin.path == pendingSelection)
            {
                pendingSelection.clear();
                selected = plugin;
                say("Selected " + GuiModelHelpers::label(plugin) + " from "
                    + plugin.path);
            }
            else
                say("Found " + GuiModelHelpers::label(plugin));
        };

        scanner.onScanFailed = [this](const Hosting::ModuleScan& scan)
        { say(GuiModelHelpers::scanFailureText(scan)); };

        scanner.onFinished = [this, &scanner, selects]
        {
            const auto& found = scanner.result();

            if (selects)
                pendingSelection.clear();

            say(eacp::Strings::format("Scan finished: {} plugins found, {} failed",
                                      found.plugins.size(),
                                      found.failures.size()));
        };
    }

    void say(std::string line)
    {
        status = line;
        log.add(std::move(line));
        ++changes;
    }

    void startScan(TargetScanner& scanner,
                   const Vector<std::string>& targets,
                   int jobs,
                   int timeoutMs)
    {
        if (workerCommand.has_value())
            scanner.setWorkerCommand(*workerCommand);

        scanner.start(targets, false, std::max(1, jobs), std::max(1000, timeoutMs));
    }

    // The scannable targets of `paths`, the others logged.
    Vector<std::string> hostableTargets(const Vector<std::string>& paths)
    {
        const auto targets = expandTargets(formats, paths);

        for (const auto& unknown: targets.unknown)
            say("Nothing to validate at " + unknown
                + ": no plugin format claims it, or nothing is there");

        return targets.hostable;
    }

    // A new run of `plugin` with `options`, started and selected.
    const Session& startRun(const Hosting::PluginDescription& plugin,
                            ToolOptions options)
    {
        auto& added =
            *runs.add(EA::makeOwned<GuiRun>(plugin, std::move(options), editors));
        auto& session = added.session();

        if (!executable.empty())
            session.setWorkerExecutable(executable);

        if (workerCommand.has_value())
            session.setScanWorkerCommand(*workerCommand);

        session.start();

        runIndex = runs.size() - 1;
        testIndex = -1;
        return session;
    }

    GuiRun* runningRun() const
    {
        for (const auto& run: runs)
            if (!run->session().isFinished())
                return run.get();

        return nullptr;
    }

    int scansCompleted() const
    {
        return (folderScanner.isRunning() ? folderScanner.completed() : 0)
               + (openScanner.isRunning() ? openScanner.completed() : 0)
               + (isSweeping() ? sweepDone : 0);
    }

    int scansTotal() const
    {
        return (folderScanner.isRunning() ? folderScanner.total() : 0)
               + (openScanner.isRunning() ? openScanner.total() : 0)
               + (isSweeping() ? sweepTotal : 0);
    }

    Validator::EditorSupport editors;

    // Before the scanners, which refer to it.
    Hosting::FormatManager formats;

    std::string executable;
    std::optional<Hosting::WorkerCommand> workerCommand;

    TargetScanner folderScanner {formats};
    TargetScanner openScanner {formats};
    std::string pendingSelection;

    // The plugin database and the sweep of the default folders into it, the
    // current one or the last. Empty until loadCache() or a sweep, which then
    // takes the default path.
    std::string cachePath;
    OwningPointer<Hosting::ScanSession> sweep;
    int sweepDone = 0;
    int sweepTotal = 0;

    // The list's classes that came from the database (pluginKey), so the next
    // time it is listed, those it dropped go.
    std::unordered_set<std::string> fromDatabase;

    PluginList list;
    std::optional<Hosting::PluginDescription> selected;

    Vector<OwningPointer<GuiRun>> runs;
    int runIndex = -1;
    int testIndex = -1;

    Vector<std::string> log;
    std::string status = "Pick, open or drop a plugin, or scan for them";
    int changes = 0;
};

GuiModel::GuiModel(Validator::EditorSupport editors,
                   std::function<void(Hosting::FormatManager&)> addFormats)
    : impl(EA::makeOwned<Impl>(std::move(editors), addFormats))
{
}

GuiModel::~GuiModel() = default;

void GuiModel::setWorkerExecutable(std::string executable)
{
    impl->executable = std::move(executable);
}

void GuiModel::setScanWorkerCommand(Hosting::WorkerCommand command)
{
    impl->workerCommand = std::move(command);
}

const Hosting::FormatManager& GuiModel::formats() const
{
    return impl->formats;
}

bool GuiModel::loadCache(std::string path)
{
    impl->cachePath = std::move(path);

    auto cache = Hosting::PluginCache(impl->databasePath());
    Hosting::useFormatStamps(cache, impl->formats);

    const auto loaded = cache.load();
    const auto held = cache.plugins();
    impl->listDatabase(held);

    if (loaded)
        impl->say(eacp::Strings::format(
            "{} plugins from the last scan; Scan looks for what changed",
            held.size()));

    return loaded;
}

const std::string& GuiModel::cachePath() const
{
    return impl->databasePath();
}

void GuiModel::scanDefaultFolders(ScanKind kind)
{
    // One scan of the folders at a time: each is a pool of scanJobs workers.
    if (impl->folderScanner.isRunning())
        impl->folderScanner.cancel();

    impl->startSweep(kind, scanJobs, settings.timeoutMs);
}

void GuiModel::scanFolder(const std::string& folder)
{
    if (impl->isSweeping())
        impl->sweep->cancel();

    const auto path = GuiModelHelpers::trimmedPath(folder);
    const auto targets = impl->hostableTargets({path});
    impl->say(eacp::Strings::format("Scanning {}: {} targets", path, targets.size()));
    impl->startScan(impl->folderScanner, targets, scanJobs, settings.timeoutMs);
}

void GuiModel::openPlugin(const std::string& path)
{
    const auto target = GuiModelHelpers::trimmedPath(path);
    const auto targets = impl->hostableTargets({target});

    if (targets.empty())
        return;

    // A bundle or an identifier is its own one target, whose first class is
    // picked once found; nothing in a folder is picked for the user.
    impl->pendingSelection =
        targets.size() == 1 && targets[0] == target ? target : std::string();

    impl->say("Scanning " + target);
    impl->startScan(impl->openScanner, targets, scanJobs, settings.timeoutMs);
}

void GuiModel::cancelScan()
{
    if (!isScanning())
        return;

    impl->folderScanner.cancel();
    impl->openScanner.cancel();

    // Saves what it scanned, and says so.
    if (impl->isSweeping())
        impl->sweep->cancel();
    else
        impl->say("Scan stopped");
}

bool GuiModel::isScanning() const
{
    return impl->folderScanner.isRunning() || impl->openScanner.isRunning()
           || impl->isSweeping();
}

const PluginList& GuiModel::plugins() const
{
    return impl->list;
}

void GuiModel::setFilter(std::string text)
{
    impl->list.setFilter(std::move(text));
    ++impl->changes;
}

void GuiModel::selectPlugin(int row)
{
    if (row < 0 || row >= impl->list.size())
        impl->selected.reset();
    else
        impl->selected = impl->list[row];

    impl->pendingSelection.clear();
    ++impl->changes;
}

int GuiModel::selectedPluginRow() const
{
    if (!impl->selected.has_value())
        return -1;

    return impl->list.rowOf(*impl->selected);
}

const Hosting::PluginDescription* GuiModel::selectedPlugin() const
{
    return impl->selected.has_value() ? &*impl->selected : nullptr;
}

bool GuiModel::setSeed(std::string_view text)
{
    const auto trimmed = eacp::Strings::trim(text);

    if (trimmed.empty())
    {
        settings.seed = 0;
        ++impl->changes;
        return true;
    }

    const auto seed = parseSeed(trimmed);

    if (!seed.has_value())
    {
        impl->say("Not a seed: " + std::string(trimmed)
                  + " (a number such as 0x2026, or empty for a random one)");
        return false;
    }

    settings.seed = *seed;
    ++impl->changes;
    return true;
}

void GuiModel::addMessage(std::string line)
{
    impl->say(std::move(line));
}

bool GuiModel::canRun() const
{
    return impl->selected.has_value() && !isRunning();
}

bool GuiModel::run()
{
    if (isRunning())
    {
        impl->say("A run is under way: stop it first");
        return false;
    }

    if (!impl->selected.has_value())
    {
        impl->say("Pick a plugin to validate first");
        return false;
    }

    const auto plugin = *impl->selected;
    const auto& session = impl->startRun(plugin, toolOptionsFor(settings, plugin));

    const auto& validation = session.options().validation;
    impl->say("Validating " + GuiModelHelpers::label(plugin) + " at strictness "
              + std::to_string(validation.strictness) + ", seed "
              + seedText(validation.seed));
    return true;
}

bool GuiModel::canRerunTest() const
{
    const auto* run = currentRun();

    if (run == nullptr || impl->testIndex < 0 || isRunning())
        return false;

    return validTestNames().contains(run->tests()[impl->testIndex].test);
}

bool GuiModel::rerunTest()
{
    if (isRunning())
    {
        impl->say("A run is under way: stop it first");
        return false;
    }

    const auto* run = currentRun();

    if (run == nullptr || impl->testIndex < 0)
    {
        impl->say("Pick a test to run it again");
        return false;
    }

    // Copied, as the run that is selected changes.
    const auto plugin = run->plugin();
    const auto test = run->tests()[impl->testIndex].test;
    auto options = reproOptionsFor(run->session().options(), plugin, test);

    if (!validTestNames().contains(test))
    {
        impl->say("'" + test + "' is not a test that runs alone");
        return false;
    }

    const auto& session = impl->startRun(plugin, std::move(options));

    impl->say("Running " + test + " of " + GuiModelHelpers::label(plugin)
              + " again, seed " + seedText(session.options().validation.seed) + ": "
              + session.options().command);
    return true;
}

void GuiModel::stop()
{
    if (auto* run = impl->runningRun())
    {
        run->session().cancel();
        impl->say("Stopping the run of " + GuiModelHelpers::label(run->plugin()));
    }
}

bool GuiModel::isRunning() const
{
    return impl->runningRun() != nullptr;
}

int GuiModel::numRuns() const
{
    return impl->runs.size();
}

const GuiRun& GuiModel::getRun(int index) const
{
    return *impl->runs[index];
}

void GuiModel::selectRun(int index)
{
    const auto newIndex = index >= 0 && index < impl->runs.size() ? index : -1;

    if (newIndex != impl->runIndex)
        impl->testIndex = -1;

    impl->runIndex = newIndex;
    ++impl->changes;
}

int GuiModel::selectedRun() const
{
    return impl->runIndex;
}

const GuiRun* GuiModel::currentRun() const
{
    if (impl->runIndex < 0)
        return nullptr;

    return impl->runs[impl->runIndex].get();
}

void GuiModel::selectTest(int row)
{
    const auto* run = currentRun();
    const auto valid = run != nullptr && row >= 0 && row < run->tests().size();

    impl->testIndex = valid ? row : -1;
    ++impl->changes;
}

int GuiModel::selectedTest() const
{
    return impl->testIndex;
}

Vector<std::string> GuiModel::selectedTestMessages() const
{
    const auto* run = currentRun();

    if (run == nullptr || impl->testIndex < 0)
        return {};

    const auto& row = run->tests()[impl->testIndex];
    auto messages = Vector<std::string>();

    messages.add(row.test + ": " + row.statusText());

    if (!row.running)
        messages.add("Duration " + durationText(row.result.durationMs) + ", seed "
                     + seedText(row.result.seed) + ", repeat "
                     + std::to_string(row.result.repeat + 1));

    for (const auto& message: row.result.messages)
        messages.add(message);

    return messages;
}

std::string GuiModel::reproCommand() const
{
    const auto* run = currentRun();

    if (run == nullptr)
        return {};

    return run->reproCommand(impl->testIndex);
}

bool GuiModel::saveReports(const std::string& jsonPath)
{
    const auto* run = currentRun();

    if (run == nullptr || !run->session().isFinished())
    {
        impl->say("Pick a finished run to save its report");
        return false;
    }

    auto tool = ToolOptions();
    tool.jsonResults = jsonPath;
    tool.junitXml =
        std::filesystem::path(jsonPath).replace_extension(".xml").string();

    writeReports(run->session().report(), tool);
    impl->say("Saved " + tool.jsonResults + " and " + tool.junitXml);
    return true;
}

const Vector<std::string>& GuiModel::logLines() const
{
    if (const auto* run = currentRun())
        return run->log();

    return impl->log;
}

const Vector<std::string>& GuiModel::appLog() const
{
    return impl->log;
}

double GuiModel::progress() const
{
    if (const auto* run = impl->runningRun())
        return run->total() > 0 ? static_cast<double>(run->done()) / run->total()
                                : 0.0;

    if (isScanning())
        return impl->scansTotal() > 0 ? static_cast<double>(impl->scansCompleted())
                                            / impl->scansTotal()
                                      : 0.0;

    if (const auto* run = currentRun())
        return run->total() > 0 ? static_cast<double>(run->done()) / run->total()
                                : 0.0;

    return 0.0;
}

std::string GuiModel::progressText() const
{
    if (const auto* run = impl->runningRun())
    {
        if (run->session().wasCancelled())
            return "Stopping\xE2\x80\xA6";

        if (run->total() == 0)
            return "Scanning " + run->plugin().name + "\xE2\x80\xA6";

        auto text =
            eacp::Strings::format("{} of {} tests", run->done(), run->total());
        const auto running = run->runningTests();

        // The longest running first, then how many more beside it.
        if (!running.empty())
            text += ": running " + running[0];

        if (running.size() > 1)
            text += eacp::Strings::format(" and {} more", running.size() - 1);

        return text;
    }

    if (isScanning())
        return eacp::Strings::format("Scanning\xE2\x80\xA6 {} of {}",
                                     impl->scansCompleted(),
                                     impl->scansTotal());

    if (const auto* run = currentRun())
        return GuiModelHelpers::capitalised(std::string(toString(run->status())))
               + ": " + GuiModelHelpers::summaryText(run->session().summary());

    return "Idle";
}

const std::string& GuiModel::statusText() const
{
    return impl->status;
}

void GuiModel::poll()
{
    impl->folderScanner.poll();
    impl->openScanner.poll();

    if (impl->isSweeping())
        impl->sweep->poll();

    // Every run: a finished one's poll() is a no-op, except the first after a
    // session that finished in start() (a setup problem), which fires its
    // onFinished.
    for (auto i = 0; i < impl->runs.size(); ++i)
    {
        auto& run = *impl->runs[i];
        run.session().poll();

        if (run.session().isFinished() && !run.announced)
        {
            run.announced = true;
            impl->say("Finished " + GuiModelHelpers::label(run.plugin()) + ": "
                      + std::string(toString(run.status())));
        }
    }
}

void GuiModel::waitForActivity(int capMs)
{
    if (auto* run = impl->runningRun())
    {
        run->session().waitForActivity(capMs);
        return;
    }

    if (impl->openScanner.isRunning())
        impl->openScanner.waitForActivity(capMs);
    else if (impl->folderScanner.isRunning())
        impl->folderScanner.waitForActivity(capMs);
    else if (impl->isSweeping())
        impl->sweep->waitForActivity(capMs);
}

int GuiModel::revision() const
{
    auto total = impl->changes;

    for (const auto& run: impl->runs)
        total += run->revision();

    return total;
}

} // namespace MakeASound::Stressor
