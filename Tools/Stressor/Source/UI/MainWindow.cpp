#include "MainWindow.h"
#include "PluginPicker.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Clipboard.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <utility>

namespace MakeASound::Stressor::UI
{

// Named rather than anonymous, for the unity batch this shares with the
// window's other files.
namespace MainWindowHelpers
{
constexpr auto gap = 8.f;
constexpr auto rowHeight = 22.f;
constexpr auto resultsTab = 0;
constexpr auto logTab = 1;

void showDim(Widgets::Label& label)
{
    label.setThemeColour(Widgets::ThemeKeys::dimText);
    label.setInterceptsMouseClicks(false);
}

void showHeading(Widgets::Label& label)
{
    label.setFontSize(15.f);
    label.setFontStyle(Widgets::FontStyle::Bold);
}

void paintRowBackground(Widgets::Graphics& g,
                        const Widgets::Rect& bounds,
                        bool selected)
{
    if (!selected)
        return;

    g.setColour(Widgets::defaultTheme().get(Widgets::ThemeKeys::accentDim));
    g.fillRect(bounds);
}

// Text in a cell, clipped to it.
void drawCell(Widgets::Graphics& g,
              const std::string& text,
              const Widgets::Rect& bounds,
              const Widgets::Color& colour)
{
    auto state = Widgets::Graphics::ScopedState(g);
    g.reduceClipRegion(bounds);
    g.setColour(colour);
    g.drawText(text, bounds.inset(6.f, 0.f));
}

Widgets::Color textColour()
{
    return Widgets::defaultTheme().get(Widgets::ThemeKeys::text);
}

Widgets::Color dimColour()
{
    return Widgets::defaultTheme().get(Widgets::ThemeKeys::dimText);
}

Widgets::Color statusColour(std::string_view status)
{
    if (status == "passed")
        return {0.40f, 0.80f, 0.48f};

    if (status == "failed" || status == "error")
        return {0.93f, 0.40f, 0.38f};

    if (status == "cancelled")
        return {0.90f, 0.70f, 0.32f};

    if (status == "running")
        return Widgets::defaultTheme().get(Widgets::ThemeKeys::accent);

    return dimColour();
}

std::string pluginText(const Hosting::PluginDescription& plugin)
{
    return plugin.name + " (" + std::string(formatLabel(plugin.format)) + ")";
}

// eacp's components have no disabled state: a disabled button takes no clicks
// and is drawn faded over (MainWindow::paintOverChildren).
void enable(Widgets::Button& button, bool enabled)
{
    button.setInterceptsMouseClicks(enabled);
}

void fade(Widgets::Graphics& g, const Widgets::Component& component)
{
    auto colour = Widgets::defaultTheme().get(Widgets::ThemeKeys::background);
    colour.a = 0.6f;
    g.setColour(colour);
    g.fillRect(component.getBounds());
}
} // namespace MainWindowHelpers

// PluginRows

PluginRows::PluginRows(GuiModel& modelToUse)
    : model(modelToUse)
{
}

int PluginRows::getNumRows()
{
    return model.plugins().size();
}

void PluginRows::paintRow(Widgets::Graphics& g,
                          int,
                          const Widgets::Rect& bounds,
                          bool selected)
{
    MainWindowHelpers::paintRowBackground(g, bounds, selected);
}

void PluginRows::paintCell(Widgets::Graphics& g,
                           int row,
                           int column,
                           const Widgets::Rect& bounds,
                           bool)
{
    if (row >= model.plugins().size())
        return;

    const auto& plugin = model.plugins()[row];
    auto text = std::string();

    switch (column)
    {
        case 0:
            text = plugin.name;
            break;
        case 1:
            text = std::string(formatLabel(plugin.format));
            break;
        case 2:
            text = plugin.vendor;
            break;
        default:
            text = plugin.version;
            break;
    }

    MainWindowHelpers::drawCell(g,
                                text,
                                bounds,
                                column == 0 ? MainWindowHelpers::textColour()
                                            : MainWindowHelpers::dimColour());
}

void PluginRows::selectedRowChanged(int row)
{
    model.selectPlugin(row);
}

// RunRows

RunRows::RunRows(GuiModel& modelToUse)
    : model(modelToUse)
{
}

int RunRows::getNumRows()
{
    return model.numRuns();
}

void RunRows::paintRow(Widgets::Graphics& g,
                       int,
                       const Widgets::Rect& bounds,
                       bool selected)
{
    MainWindowHelpers::paintRowBackground(g, bounds, selected);
}

void RunRows::paintCell(Widgets::Graphics& g,
                        int row,
                        int column,
                        const Widgets::Rect& bounds,
                        bool)
{
    if (row >= model.numRuns())
        return;

    const auto& run = model.getRun(row);
    const auto status = std::string(toString(run.status()));

    switch (column)
    {
        case 0:
            MainWindowHelpers::drawCell(g,
                                        MainWindowHelpers::pluginText(run.plugin()),
                                        bounds,
                                        MainWindowHelpers::textColour());
            break;
        case 1:
            MainWindowHelpers::drawCell(
                g, status, bounds, MainWindowHelpers::statusColour(status));
            break;
        case 2:
        {
            const auto tests = run.total() > 0 ? std::to_string(run.done()) + " / "
                                                     + std::to_string(run.total())
                                               : std::string("\xE2\x80\x93");
            MainWindowHelpers::drawCell(
                g, tests, bounds, MainWindowHelpers::textColour());
            break;
        }
        default:
            MainWindowHelpers::drawCell(g,
                                        durationText(run.durationMs()),
                                        bounds,
                                        MainWindowHelpers::dimColour());
            break;
    }
}

void RunRows::selectedRowChanged(int row)
{
    model.selectRun(row);
}

// TestRows

TestRows::TestRows(GuiModel& modelToUse)
    : model(modelToUse)
{
}

int TestRows::getNumRows()
{
    const auto* run = model.currentRun();
    return run == nullptr ? 0 : run->tests().size();
}

void TestRows::paintRow(Widgets::Graphics& g,
                        int,
                        const Widgets::Rect& bounds,
                        bool selected)
{
    MainWindowHelpers::paintRowBackground(g, bounds, selected);
}

void TestRows::paintCell(Widgets::Graphics& g,
                         int row,
                         int column,
                         const Widgets::Rect& bounds,
                         bool)
{
    const auto* run = model.currentRun();

    if (run == nullptr || row >= run->tests().size())
        return;

    const auto& test = run->tests()[row];
    const auto status = test.statusText();

    switch (column)
    {
        case 0:
        {
            auto name = test.test;

            if (run->session().options().validation.repeats > 1)
                name += " #" + std::to_string(test.repeat + 1);

            MainWindowHelpers::drawCell(
                g, name, bounds, MainWindowHelpers::textColour());
            break;
        }
        case 1:
            MainWindowHelpers::drawCell(
                g, status, bounds, MainWindowHelpers::statusColour(status));
            break;
        case 2:
            MainWindowHelpers::drawCell(g,
                                        durationText(test.durationMs()),
                                        bounds,
                                        MainWindowHelpers::dimColour());
            break;
        default:
        {
            // A setup result (a scan error, an external validator skipped
            // while planning) has no seed.
            const auto seed = test.running ? run->session().options().validation.seed
                                           : test.result.seed;
            MainWindowHelpers::drawCell(g,
                                        seed != 0 ? seedText(seed)
                                                  : std::string("\xE2\x80\x93"),
                                        bounds,
                                        MainWindowHelpers::dimColour());
            break;
        }
    }
}

void TestRows::selectedRowChanged(int row)
{
    model.selectTest(row);
}

void TestRows::rowClicked(int, const Widgets::MouseEvent& event)
{
    if (eacp::Graphics::isPopupMenuClick(event.button, event.modifiers))
        onMenu(event);
}

// TextRows

int TextRows::getNumRows()
{
    return source ? source().size() : 0;
}

void TextRows::paintRow(Widgets::Graphics& g,
                        int row,
                        const Widgets::Rect& bounds,
                        bool selected)
{
    MainWindowHelpers::paintRowBackground(g, bounds, selected);

    if (!source || row >= source().size())
        return;

    MainWindowHelpers::drawCell(
        g, source()[row], bounds.inset(2.f, 0.f), MainWindowHelpers::textColour());
}

// PluginPanel

PluginPanel::PluginPanel(GuiModel& modelToUse)
    : model(modelToUse)
{
    MainWindowHelpers::showHeading(heading);
    MainWindowHelpers::showDim(chosen);

    scan.onClick = [this]
    {
        model.scanDefaultFolders(ScanKind::incremental);
        onScanStarted();
    };

    forceScan.onClick = [this]
    {
        model.scanDefaultFolders(ScanKind::force);
        onScanStarted();
    };

    scanFolderButton.onClick = [this] { scanFolder(); };

    filter.setPlaceholder("Filter by name, vendor or format");
    filter.onTextChange = [this](const std::string& text)
    {
        model.setFilter(text);
        refresh();
    };

    scanList.setModel(&scanRows);
    scanList.setRowHeight(MainWindowHelpers::rowHeight);
    scanList.setColumns(
        {{"Name", 150.f}, {"Format", 52.f}, {"Vendor", 92.f}, {"Version", 60.f}});
    MainWindowHelpers::showDim(scanHint);
    scanHint.setJustification(Widgets::Justification::Centred);

    openButton.onClick = [this] { openPlugin(); };
    MainWindowHelpers::showDim(dropHint);
    dropHint.setJustification(Widgets::Justification::Centred);

    addAndMakeVisible(heading);
    addAndMakeVisible(chosen);
    addAndMakeVisible(scan);
    addAndMakeVisible(forceScan);
    addAndMakeVisible(scanFolderButton);
    addAndMakeVisible(filter);
    addAndMakeVisible(scanList);
    addAndMakeVisible(scanHint);
    addAndMakeVisible(openButton);
    addAndMakeVisible(dropHint);

    refresh();
}

void PluginPanel::refresh()
{
    // The plugin and its bundle's name; the whole path is in the log.
    const auto* plugin = model.selectedPlugin();
    chosen.setText(plugin == nullptr
                       ? std::string("No plugin chosen")
                       : MainWindowHelpers::pluginText(*plugin) + "  \xC2\xB7  "
                             + std::filesystem::path(plugin->path)
                                   .filename()
                                   .string());

    const auto selectedRow = model.selectedPluginRow();

    scanList.updateContent();
    scanList.setSelectedRow(selectedRow);

    // Brought into view when it changes, not on every refresh, which would
    // pull the list back while the user scrolls it during a scan.
    if (selectedRow >= 0 && selectedRow != shownSelection)
        scanList.scrollToRow(selectedRow);

    shownSelection = selectedRow;

    scanList.repaint();
    scanHint.setVisible(model.plugins().size() == 0);

    if (model.plugins().size() == 0 && !model.plugins().all().empty())
        scanHint.setText("No plugin matches the filter");
    else
        scanHint.setText("Scan, open or drop a plugin");
}

void PluginPanel::paint(Widgets::Graphics& g)
{
    const auto& theme = getHostTheme();

    g.setColour(theme.get(Widgets::ThemeKeys::panel));
    g.fillRoundedRect(getLocalBounds(), 6.f);

    if (dragOver)
    {
        g.setColour(theme.get(Widgets::ThemeKeys::accent));
        g.drawRoundedRect(getLocalBounds().inset(1.f), 6.f, 2.f);
    }
}

void PluginPanel::resized()
{
    const auto gap = MainWindowHelpers::gap;
    auto area = getLocalBounds().inset(gap);

    heading.setBounds(area.removeFromTop(22.f));
    chosen.setBounds(area.removeFromTop(20.f));
    area.removeFromTop(gap);

    auto buttons = area.removeFromTop(28.f);
    const auto third = (buttons.w - 2.f * gap) / 3.f;
    scan.setBounds(buttons.removeFromLeft(third));
    buttons.removeFromLeft(gap);
    forceScan.setBounds(buttons.removeFromLeft(third));
    buttons.removeFromLeft(gap);
    scanFolderButton.setBounds(buttons);
    area.removeFromTop(gap);

    filter.setBounds(area.removeFromTop(26.f));
    area.removeFromTop(gap);

    dropHint.setBounds(area.removeFromBottom(20.f));
    area.removeFromBottom(4.f);
    openButton.setBounds(area.removeFromBottom(28.f));
    area.removeFromBottom(gap);

    scanList.setBounds(area);
    scanHint.setBounds(area.withY(area.y + 24.f).withHeight(area.h - 24.f));
}

bool PluginPanel::isInterestedInFileDrop(const Vector<std::string>& files)
{
    return files.size() == 1;
}

void PluginPanel::fileDragEnter(const Vector<std::string>&, Widgets::Point)
{
    dragOver = true;
    repaint();
}

void PluginPanel::fileDragExit(const Vector<std::string>&)
{
    dragOver = false;
    repaint();
}

void PluginPanel::filesDropped(const Vector<std::string>& files, Widgets::Point)
{
    dragOver = false;
    repaint();
    open(files[0]);
}

void PluginPanel::openPlugin()
{
    choosePluginAsync(
        [this](const std::optional<std::string>& path)
        {
            if (path.has_value())
                open(*path);
        });
}

void PluginPanel::scanFolder()
{
    auto options = eacp::Apps::FilePickerOptions();
    options.title = "Scan a folder of plugins";

    eacp::Apps::chooseDirectoryAsync(options,
                                     [this](const std::optional<std::string>& path)
                                     {
                                         if (!path.has_value())
                                             return;

                                         model.scanFolder(*path);
                                         onScanStarted();
                                     });
}

void PluginPanel::open(const std::string& path)
{
    model.openPlugin(path);
    onScanStarted();
}

// ResultsPage

ResultsPage::ResultsPage(GuiModel& modelToUse)
    : model(modelToUse)
{
    tests.setModel(&testRows);
    tests.setRowHeight(MainWindowHelpers::rowHeight);
    tests.setColumns(
        {{"Test", 260.f}, {"Status", 80.f}, {"Duration", 90.f}, {"Seed", 160.f}});

    testRows.onMenu = [this](const Widgets::MouseEvent& event)
    { showRowMenu(event); };

    detailRows.source = [this]() -> const Vector<std::string>& { return detailLines; };
    details.setModel(&detailRows);
    details.setRowHeight(18.f);

    copy.onClick = [this] { copyRepro(); };
    rerun.onClick = [this] { rerunTest(); };
    save.onClick = [this] { saveReport(); };

    addAndMakeVisible(tests);
    addAndMakeVisible(details);
    addAndMakeVisible(copy);
    addAndMakeVisible(rerun);
    addAndMakeVisible(save);
}

void ResultsPage::refresh()
{
    tests.updateContent();
    tests.setSelectedRow(model.selectedTest());
    tests.repaint();

    detailLines = model.selectedTestMessages();
    details.updateContent();
    details.repaint();

    const auto* run = model.currentRun();
    const auto canCopy = !model.reproCommand().empty();
    const auto canRerun = model.canRerunTest();
    const auto canSave = run != nullptr && run->session().isFinished();

    if (canCopy != copyEnabled || canRerun != rerunEnabled
        || canSave != saveEnabled)
    {
        copyEnabled = canCopy;
        rerunEnabled = canRerun;
        saveEnabled = canSave;
        MainWindowHelpers::enable(copy, copyEnabled);
        MainWindowHelpers::enable(rerun, rerunEnabled);
        MainWindowHelpers::enable(save, saveEnabled);
        repaint();
    }
}

void ResultsPage::paintOverChildren(Widgets::Graphics& g)
{
    if (!copyEnabled)
        MainWindowHelpers::fade(g, copy);

    if (!rerunEnabled)
        MainWindowHelpers::fade(g, rerun);

    if (!saveEnabled)
        MainWindowHelpers::fade(g, save);
}

void ResultsPage::repaintRows()
{
    tests.repaint();
}

void ResultsPage::resized()
{
    const auto gap = MainWindowHelpers::gap;
    auto area = getLocalBounds().inset(4.f);

    auto buttons = area.removeFromBottom(28.f);
    copy.setBounds(buttons.removeFromLeft(170.f));
    buttons.removeFromLeft(gap);
    rerun.setBounds(buttons.removeFromLeft(100.f));
    buttons.removeFromLeft(gap);
    save.setBounds(buttons.removeFromLeft(120.f));
    area.removeFromBottom(gap);

    tests.setBounds(area.removeFromTop(area.h * 0.62f));
    area.removeFromTop(gap);
    details.setBounds(area);
}

void ResultsPage::copyRepro()
{
    const auto command = model.reproCommand();

    if (command.empty())
    {
        model.addMessage("Pick a test to copy its repro command");
        return;
    }

    if (eacp::Clipboard::copyText(command))
        model.addMessage("Copied: " + command);
    else
        model.addMessage("Could not copy to the clipboard: " + command);
}

// The selected test again, alone, as the repro command would run it: a new
// run, which the model selects, so the page shows it from the start.
void ResultsPage::rerunTest()
{
    if (model.rerunTest())
        refresh();
}

void ResultsPage::saveReport()
{
    const auto* run = model.currentRun();

    if (run == nullptr || !run->session().isFinished())
    {
        model.addMessage("Pick a finished run to save its report");
        return;
    }

    auto options = eacp::Apps::FileSaveOptions();
    options.title = "Save the run's report (JSON, and JUnit XML beside it)";
    options.allowedExtensions = {"json"};
    options.suggestedName = run->plugin().name + "-report.json";

    eacp::Apps::chooseSaveFileAsync(options,
                                    [this](const std::optional<std::string>& path)
                                    {
                                        if (path.has_value())
                                            model.saveReports(*path);
                                    });
}

void ResultsPage::showRowMenu(const Widgets::MouseEvent& event)
{
    rowMenu.clear();
    rowMenu.addItem(
        "Copy repro command", [this] { copyRepro(); }, !model.reproCommand().empty());
    rowMenu.addItem("Rerun test", [this] { rerunTest(); }, model.canRerunTest());
    rowMenu.showAtMouse(tests, event);
}

// MainWindow

MainWindow::MainWindow(const GuiRequest& request, Validator::EditorSupport editors)
    : model(std::move(editors))
{
    run.onClick = [this] { startRun(); };
    stop.onClick = [this] { stopRun(); };

    for (auto level = 1; level <= 10; ++level)
        strictness.addItem("Strictness " + std::to_string(level));

    strictness.setSelectedIndex(model.settings.strictness - 1);
    strictness.onChange = [this](int index) { model.settings.strictness = index + 1; };

    seed.setPlaceholder("Seed: random");
    seed.onReturnKey = [this](const std::string& text) { model.setSeed(text); };

    options.onClick = [this] { showOptions(); };

    pluginPanel.onScanStarted = [this]
    {
        // The scan's log is the window's own, shown with no run selected.
        model.selectRun(-1);
        showTab(MainWindowHelpers::logTab);
    };

    MainWindowHelpers::showHeading(runsHeading);
    runs.setModel(&runRows);
    runs.setRowHeight(MainWindowHelpers::rowHeight);
    runs.setColumns(
        {{"Plugin", 260.f}, {"Status", 90.f}, {"Tests", 90.f}, {"Duration", 90.f}});
    MainWindowHelpers::showDim(runsHint);
    runsHint.setJustification(Widgets::Justification::Centred);

    logRows.source = [this]() -> const Vector<std::string>&
    { return model.logLines(); };
    logView.setModel(&logRows);
    logView.setRowHeight(18.f);

    details.addTab("Results", results);
    details.addTab("Log", logView);
    details.setCurrentTabIndex(MainWindowHelpers::resultsTab);
    details.onChange = [this](int index)
    {
        if (index == MainWindowHelpers::logTab)
            scrollLogToEnd();
    };

    MainWindowHelpers::showDim(status);

    addAndMakeVisible(run);
    addAndMakeVisible(stop);
    addAndMakeVisible(strictness);
    addAndMakeVisible(seed);
    addAndMakeVisible(options);
    addAndMakeVisible(progress);
    addAndMakeVisible(pluginPanel);
    addAndMakeVisible(runsHeading);
    addAndMakeVisible(runs);
    addAndMakeVisible(runsHint);
    addAndMakeVisible(details);
    addAndMakeVisible(status);

    // The last scan's plugins, listed before any scan.
    model.loadCache();

    if (!request.pluginPath.empty())
    {
        model.openPlugin(request.pluginPath);
        showTab(MainWindowHelpers::logTab);
    }

    refresh();
}

GuiModel& MainWindow::getModel()
{
    return model;
}

void MainWindow::showTab(int index)
{
    details.setCurrentTabIndex(index);

    if (index == MainWindowHelpers::logTab)
        scrollLogToEnd();
}

// Once the Log page has its size: scrolled while hidden, the list has no
// height to scroll against and would show its last line at the top.
void MainWindow::scrollLogToEnd()
{
    const auto rows = model.logLines().size();

    if (rows > 0)
        logView.scrollToRow(rows - 1);
}

void MainWindow::poll()
{
    model.poll();

    if (model.revision() != seenRevision)
        refresh();
    else if (model.isRunning())
    {
        // Durations tick with no news.
        runs.repaint();
        results.repaintRows();
    }

    progress.setValue(model.progress());
    progress.setText(model.progressText());
}

void MainWindow::refresh()
{
    seenRevision = model.revision();

    pluginPanel.refresh();

    runs.updateContent();
    runs.setSelectedRow(model.selectedRun());
    runs.repaint();
    runsHint.setVisible(model.numRuns() == 0);

    results.refresh();

    // The log follows its end while it grows, and starts at the end when it is
    // another log.
    const auto& lines = model.logLines();
    const auto* shown = static_cast<const void*>(&lines);
    const auto grew = shown != seenLog || lines.size() != seenLogLines;

    logView.updateContent();

    if (grew && details.getCurrentTabIndex() == MainWindowHelpers::logTab)
        scrollLogToEnd();

    logView.repaint();
    seenLog = shown;
    seenLogLines = lines.size();

    status.setText(model.statusText());
    refreshButtons();
}

void MainWindow::refreshButtons()
{
    const auto newRun = model.canRun();
    const auto newStop = model.isRunning() || model.isScanning();

    if (newRun != runEnabled || newStop != stopEnabled)
    {
        runEnabled = newRun;
        stopEnabled = newStop;
        MainWindowHelpers::enable(run, runEnabled);
        MainWindowHelpers::enable(stop, stopEnabled);
        repaint();
    }
}

void MainWindow::startRun()
{
    // A seed typed and not yet confirmed with Return counts.
    if (!model.setSeed(seed.getText()))
        return;

    if (model.run())
        showTab(MainWindowHelpers::resultsTab);

    refresh();
}

void MainWindow::stopRun()
{
    if (model.isRunning())
        model.stop();
    else
        model.cancelScan();

    refresh();
}

void MainWindow::paint(Widgets::Graphics& g)
{
    g.fillAll(getHostTheme().get(Widgets::ThemeKeys::background));
}

void MainWindow::paintOverChildren(Widgets::Graphics& g)
{
    if (!runEnabled)
        MainWindowHelpers::fade(g, run);

    if (!stopEnabled)
        MainWindowHelpers::fade(g, stop);
}

void MainWindow::resized()
{
    const auto gap = MainWindowHelpers::gap;
    auto area = getLocalBounds().inset(12.f);

    layoutTopBar(area.removeFromTop(28.f));
    area.removeFromTop(12.f);

    status.setBounds(area.removeFromBottom(20.f));
    area.removeFromBottom(gap);

    pluginPanel.setBounds(area.removeFromLeft(370.f));
    area.removeFromLeft(12.f);

    runsHeading.setBounds(area.removeFromTop(22.f));
    area.removeFromTop(4.f);

    auto runsArea = area.removeFromTop(area.h * 0.3f);
    runs.setBounds(runsArea);
    runsHint.setBounds(
        runsArea.withY(runsArea.y + 24.f).withHeight(runsArea.h - 24.f));

    area.removeFromTop(12.f);
    details.setBounds(area);
}

void MainWindow::layoutTopBar(Widgets::Rect area)
{
    const auto gap = MainWindowHelpers::gap;

    run.setBounds(area.removeFromLeft(70.f));
    area.removeFromLeft(gap);
    stop.setBounds(area.removeFromLeft(70.f));
    area.removeFromLeft(gap * 2.f);
    strictness.setBounds(area.removeFromLeft(130.f));
    area.removeFromLeft(gap);
    seed.setBounds(area.removeFromLeft(130.f));
    area.removeFromLeft(gap);
    options.setBounds(area.removeFromLeft(96.f));
    area.removeFromLeft(gap * 2.f);
    progress.setBounds(area.inset(0.f, 4.f));
}

// The run options (plan.md: seed, repeats, randomise, timeout, run mode,
// workers; no realtime check, and no in-process run mode, which would stall the
// window). Each item applies at once; the next run uses them.
void MainWindow::showOptions()
{
    auto& settings = model.settings;

    optionsMenu.clear();
    optionsMenu.addSectionHeader("Seed");
    optionsMenu.addItem(
        "A random seed for each run",
        [this]
        {
            seed.setText({});
            model.setSeed({});
        },
        true,
        settings.seed == 0);

    const auto* current = model.currentRun();
    const auto runSeed =
        current != nullptr ? current->session().options().validation.seed : 0;

    optionsMenu.addItem(
        "Reuse the selected run's seed"
            + (runSeed != 0 ? " (" + seedText(runSeed) + ")" : std::string()),
        [this, runSeed]
        {
            seed.setText(seedText(runSeed));
            model.setSeed(seedText(runSeed));
        },
        runSeed != 0);

    optionsMenu.addSeparator();

    auto repeats = Widgets::PopupMenu();

    for (const auto count: {1, 2, 3, 5, 10})
        repeats.addItem(
            std::to_string(count), [this, count] { model.settings.repeats = count; },
            true,
            settings.repeats == count);

    optionsMenu.addSubMenu("Repeats", std::move(repeats));

    optionsMenu.addItem(
        "Randomise test order",
        [this] { model.settings.randomise = !model.settings.randomise; },
        true,
        settings.randomise);

    auto timeouts = Widgets::PopupMenu();

    for (const auto seconds: {10, 30, 60, 120, 300})
        timeouts.addItem(
            durationText(seconds * 1000),
            [this, seconds] { model.settings.timeoutMs = seconds * 1000; },
            true,
            settings.timeoutMs == seconds * 1000);

    optionsMenu.addSubMenu("Timeout per test", std::move(timeouts));

    auto runMode = Widgets::PopupMenu();
    runMode.addItem(
        "A worker per test",
        [this] { model.settings.mode = RunMode::perTest; },
        true,
        settings.mode == RunMode::perTest);
    runMode.addItem(
        "A worker per plugin",
        [this] { model.settings.mode = RunMode::perPlugin; },
        true,
        settings.mode == RunMode::perPlugin);
    optionsMenu.addSubMenu("Run mode", std::move(runMode));

    auto workers = Widgets::PopupMenu();
    auto counts = Vector<int> {1, 2, 4, 8, 16};
    const auto defaultJobs = Hosting::defaultWorkerJobCount();

    if (std::find(counts.begin(), counts.end(), defaultJobs) == counts.end())
        counts.add(defaultJobs);

    std::sort(counts.begin(), counts.end());

    for (const auto count: counts)
        workers.addItem(
            std::to_string(count) + (count == defaultJobs ? " (default)" : ""),
            [this, count] { model.settings.jobs = count; },
            true,
            settings.jobs == count);

    optionsMenu.addSubMenu("Workers", std::move(workers));

    optionsMenu.addSeparator();
    optionsMenu.addItem(
        "Skip the editor tests",
        [this] { model.settings.skipGuiTests = !model.settings.skipGuiTests; },
        true,
        settings.skipGuiTests);

    optionsMenu.showAt(*this, options.getBounds());
}

} // namespace MakeASound::Stressor::UI
