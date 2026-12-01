// `MSValidator gui`'s model (GuiModel.h) with no window: the plugin list and
// its filter, the run options, the seed field, and, with the built MSValidator
// as its scan and validation worker, a fixture opened, scanned, selected, run
// to the end and stopped part way, its tests, log, progress, repro command and
// reports as the window shows them.

#include "MSValidatorToolHelpers.h"

#include <CommandLine.h>
#include <GuiModel.h>

#include <ScanProtocol/ScanWorker.h>

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <functional>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

namespace MSValidatorGuiModelTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::MSValidator;
using namespace MSValidatorToolHelpers;

namespace
{
std::string effect()
{
    return bundleIn(MAKEASOUND_HOST_FIXTURE_VST3_DIR, "HostFixtureEffect");
}

Hosting::PluginDescription describe(std::string name,
                                    std::string vendor,
                                    PluginFormat format,
                                    std::string path)
{
    auto plugin = Hosting::PluginDescription();
    plugin.name = std::move(name);
    plugin.vendor = std::move(vendor);
    plugin.format = format;
    plugin.path = std::move(path);
    plugin.classId = plugin.name;
    plugin.version = "1.2.0";
    return plugin;
}

void useBuiltWorkers(GuiModel& model)
{
    model.setWorkerExecutable(MAKEASOUND_MSVALIDATOR);
    model.setScanWorkerCommand(ScanProtocol::workerCommandFor(MAKEASOUND_MSVALIDATOR));
}

// Quick runs: two tests, no editors, a fixed seed.
void useQuickSettings(GuiModel& model)
{
    model.settings.strictness = 5;
    model.settings.seed = 0x2026;
    model.settings.jobs = 2;
    model.settings.skipGuiTests = true;
    model.settings.timeoutMs = 60000;
    model.settings.tests = {"Open plugin (cold)", "Plugin info"};
}

// Polls as the window's timer does until `done`, or false past `limitMs`.
bool driveUntil(GuiModel& model,
                const std::function<bool()>& done,
                int limitMs = 120000)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(limitMs);

    while (!done())
    {
        if (std::chrono::steady_clock::now() > deadline)
            return false;

        model.poll();
        model.waitForActivity(50);
    }

    return true;
}

bool logHas(const Vector<std::string>& lines, std::string_view part)
{
    for (const auto& line: lines)
        if (contains(line, part))
            return true;

    return false;
}

int countStatus(const GuiRun& run, Validator::Status status)
{
    auto count = 0;

    for (const auto& row: run.tests())
        count += !row.running && row.result.status == status ? 1 : 0;

    return count;
}

// Opens the effect and waits for its scan to select it.
bool openEffect(GuiModel& model)
{
    model.openPlugin(effect());

    return driveUntil(model,
                      [&] { return !model.isScanning() && model.selectedPlugin(); });
}
} // namespace

auto tFilter = test("MSValidatorGuiModel/theFilterMatchesEveryWord") = []
{
    const auto gain = describe("Gain", "MakeASound", PluginFormat::VST3, "/a.vst3");

    check(matchesFilter(gain, ""));
    check(matchesFilter(gain, "gain"));
    check(matchesFilter(gain, "  GAIN  vst3 "));
    check(matchesFilter(gain, "makea"));
    check(matchesFilter(gain, "1.2"));
    check(!matchesFilter(gain, "gain clap"));
    check(!matchesFilter(gain, "synth"));
};

auto tList = test("MSValidatorGuiModel/thePluginListFiltersAndReplaces") = []
{
    auto list = PluginList();
    const auto gain = describe("Gain", "MakeASound", PluginFormat::VST3, "/g.vst3");
    const auto synth = describe("Synth", "MakeASound", PluginFormat::CLAP, "/s.clap");
    const auto delay = describe("Delay", "Apple", PluginFormat::AU, "aufx:dely:appl");

    list.add(gain);
    list.add(synth);
    list.add(delay);
    check(list.size() == 3);

    // A rescan of a listed class replaces it in place.
    auto newer = gain;
    newer.version = "2.0.0";
    list.add(newer);
    check(list.size() == 3 && list.all().size() == 3);
    check(list[0].version == "2.0.0");

    list.setFilter("makeasound");
    check(list.size() == 2);
    check(list[0].name == "Gain" && list[1].name == "Synth");
    check(list.rowOf(synth) == 1);
    check(list.rowOf(delay) == -1, "filtered out");

    list.setFilter("clap");
    check(list.size() == 1 && list[0].name == "Synth");

    list.setFilter({});
    check(list.size() == 3 && list.rowOf(delay) == 2);

    list.clear();
    check(list.size() == 0 && list.all().empty());
};

auto tOptions = test("MSValidatorGuiModel/runSettingsBecomeToolOptions") = []
{
    const auto plugin = describe("Gain", "MakeASound", PluginFormat::VST3, "/g.vst3");

    auto settings = RunSettings();
    settings.strictness = 12;
    settings.seed = 0x2a;
    settings.repeats = 3;
    settings.randomise = true;
    settings.timeoutMs = 10000;
    settings.mode = RunMode::inProcess;
    settings.jobs = 3;
    settings.skipGuiTests = true;

    const auto options = toolOptionsFor(settings, plugin);
    check(options.paths.size() == 1 && options.paths[0] == "/g.vst3");
    check(options.validation.strictness == 10, "clamped to 1-10");
    check(options.validation.seed == 0x2a);
    check(options.validation.repeats == 3);
    check(options.validation.randomise);
    check(options.validation.timeoutMs == 10000);
    check(options.validation.skipGuiTests);
    check(options.mode == RunMode::perTest, "never in process from the window");
    check(options.jobs == 3);
    check(options.tests.empty());

    settings.mode = RunMode::perPlugin;
    settings.strictness = 0;
    const auto perPlugin = toolOptionsFor(settings, plugin);
    check(perPlugin.mode == RunMode::perPlugin);
    check(perPlugin.validation.strictness == 1);

    // The defaults are the command line's.
    const auto defaults = toolOptionsFor(RunSettings(), plugin);
    check(defaults.validation.strictness == 5);
    check(defaults.validation.seed == 0);
    check(defaults.jobs == Hosting::defaultWorkerJobCount());
    check(defaults.externals.auval && defaults.externals.vst3Validator);
};

auto tText = test("MSValidatorGuiModel/durationsAndSeedsAsShown") = []
{
    check(durationText(0) == "0 ms");
    check(durationText(850) == "850 ms");
    check(durationText(12345) == "12.3 s");
    check(durationText(125000) == "2 min 05 s");
    check(durationText(-5) == "0 ms");
    check(seedText(0x2026) == "0x2026");
    check(formatLabel(PluginFormat::CLAP) == "CLAP");
    check(toString(RunStatus::cancelled) == "cancelled");
};

auto tSeed = test("MSValidatorGuiModel/theSeedFieldParsesOrRefuses") = []
{
    auto model = GuiModel();

    check(model.setSeed("0x2026"));
    check(model.settings.seed == 0x2026);

    check(model.setSeed(" 42 "));
    check(model.settings.seed == 42);

    check(!model.setSeed("forty-two"));
    check(model.settings.seed == 42, "left as it was");
    check(contains(model.statusText(), "Not a seed"), model.statusText());

    check(model.setSeed(""));
    check(model.settings.seed == 0, "empty is random");
};

auto tNoPlugin = test("MSValidatorGuiModel/nothingRunsWithoutAPlugin") = []
{
    auto model = GuiModel();

    check(!model.canRun());
    check(!model.run());
    check(model.numRuns() == 0);
    check(contains(model.statusText(), "Pick a plugin"), model.statusText());
    check(model.progressText() == "Idle");
    check(model.reproCommand().empty());
    check(model.currentRun() == nullptr);
    check(&model.logLines() == &model.appLog(), "with no run, the window's log");
};

auto tMissing = test("MSValidatorGuiModel/aPathNothingClaimsIsLogged") = []
{
    auto model = GuiModel();
    const auto missing = (caseFolder("gui-model-missing") / "Nothing.vst3").string();

    model.openPlugin(missing);

    check(!model.isScanning(), "nothing to scan");
    check(model.selectedPlugin() == nullptr);
    check(logHas(model.appLog(), "Nothing to validate at " + missing));
};

auto tRun = test("MSValidatorGuiModel/opensAFixtureAndRunsIt") = []
{
    auto model = GuiModel();
    useBuiltWorkers(model);
    useQuickSettings(model);

    // A trailing separator, as a picked bundle may have.
    model.openPlugin(effect() + "/");
    check(model.isScanning());
    check(contains(model.progressText(), "Scanning"), model.progressText());

    check(driveUntil(model,
                     [&] { return !model.isScanning() && model.selectedPlugin(); }),
          "the scan selects the effect");

    check(model.plugins().size() == 1);
    check(model.selectedPluginRow() == 0);
    check(model.selectedPlugin()->path == effect());
    check(logHas(model.appLog(), "Selected "));
    check(model.canRun());

    const auto revision = model.revision();
    check(model.run());
    check(model.revision() != revision);
    check(model.isRunning() && !model.canRun(), "one run at a time");
    check(!model.run(), "a second run is refused while one runs");
    check(model.numRuns() == 1 && model.selectedRun() == 0);

    const auto& run = model.getRun(0);
    check(run.status() == RunStatus::running);

    check(driveUntil(model, [&] { return !model.isRunning(); }), "the run finishes");

    check(run.status() == RunStatus::passed, std::string(toString(run.status())));
    check(run.done() == 2 && run.total() == 2);
    check(run.tests().size() == 2);
    check(countStatus(run, Validator::Status::passed) == 2);
    check(run.durationMs() > 0);
    check(&model.logLines() == &run.log(), "the selected run's log");
    check(logHas(run.log(), "Planned 2 tests at strictness 5, seed 0x2026"));
    check(logHas(run.log(), "Plugin info: passed"));
    check(logHas(run.log(), "Finished, passed"));
    check(contains(model.progressText(), "Passed: 2 passed"), model.progressText());
    check(model.progress() == 1.0);
    check(contains(model.statusText(), "Finished "), model.statusText());
    check(model.canRun(), "another run may start");

    // The selected test: its messages, and the command that repeats it alone.
    check(model.reproCommand().empty(), "no test selected");
    model.selectTest(1);
    check(model.selectedTest() == 1);

    const auto messages = model.selectedTestMessages();
    check(messages.size() >= 2);
    check(contains(messages[0], run.tests()[1].test + ": passed"), messages[0]);
    check(contains(messages[1], "seed 0x2026"), messages[1]);

    const auto repro = model.reproCommand();
    check(contains(repro, "--tests"), repro);
    check(contains(repro, run.tests()[1].test), repro);
    check(contains(repro, "0x2026"), repro);
    check(contains(repro, "HostFixtureEffect.vst3"), repro);
    check(repro == reproCommandFor(run.session().options(),
                                   run.plugin(),
                                   run.tests()[1].test));

    // Reports, JSON and JUnit beside it.
    const auto folder = caseFolder("gui-model-reports");
    check(model.saveReports((folder / "run.json").string()));
    check(readJson(folder / "run.json").isObject());
    check(fs::exists(folder / "run.xml"));

    // Another run of the same plugin is listed beside the first, and selected.
    check(model.run());
    check(model.numRuns() == 2 && model.selectedRun() == 1);
    check(model.selectedTest() == -1);
    check(driveUntil(model, [&] { return !model.isRunning(); }));
    check(model.getRun(1).status() == RunStatus::passed);
    check(model.getRun(0).tests().size() == 2, "the first run stays as it was");
};

auto tStop = test("MSValidatorGuiModel/stopCancelsTheRun") = []
{
    auto model = GuiModel();
    useBuiltWorkers(model);
    useQuickSettings(model);
    model.settings.tests.clear();
    model.settings.jobs = 1;

    check(openEffect(model), "the effect is selected");
    check(model.run());

    // Stopped once its first test has started.
    check(driveUntil(model,
                     [&] { return !model.getRun(0).tests().empty(); }),
          "a test starts");
    model.stop();
    check(contains(model.statusText(), "Stopping"), model.statusText());

    check(driveUntil(model, [&] { return !model.isRunning(); }), "the run stops");

    const auto& run = model.getRun(0);
    check(run.status() == RunStatus::cancelled, std::string(toString(run.status())));
    check(run.session().wasCancelled());
    check(countStatus(run, Validator::Status::skipped) > 0);
    check(logHas(run.log(), "skipped: cancelled"));
    check(contains(model.progressText(), "Cancelled"), model.progressText());
    check(model.canRun());
};

auto tFolder = test("MSValidatorGuiModel/scanningAFolderListsItsPlugins") = []
{
    auto model = GuiModel();
    useBuiltWorkers(model);

    // The fixtures' folder holds one that hangs while scanned.
    model.settings.timeoutMs = 10000;
    model.scanFolder(MAKEASOUND_HOST_FIXTURE_VST3_DIR);
    check(model.isScanning());

    check(driveUntil(model, [&] { return !model.isScanning(); }), "the scan ends");

    auto names = Vector<std::string>();

    for (const auto& plugin: model.plugins().all())
        names.add(plugin.name);

    check(model.plugins().size() >= 2);
    check(model.selectedPlugin() == nullptr, "a folder picks nothing");
    check(logHas(model.appLog(), "Scan finished"));
    check(logHas(model.appLog(), "Scan crashed") || logHas(model.appLog(), "Scan failed"),
          "the fixtures that crash or hang on scan are logged");

    model.setFilter("no plugin is called this");
    check(model.plugins().size() == 0);
    model.setFilter({});
    check(model.plugins().size() == names.size());

    model.selectPlugin(0);
    check(model.selectedPlugin() != nullptr && model.selectedPluginRow() == 0);
    model.selectPlugin(-1);
    check(model.selectedPlugin() == nullptr);
};

} // namespace MSValidatorGuiModelTests
