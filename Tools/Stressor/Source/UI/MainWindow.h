#pragma once

#include "ProgressBar.h"
#include "../GuiCommand.h"
#include "../GuiModel.h"

#include <eacp/UI/DragAndDrop/FileDropTarget.h>
#include <eacp/UI/Widgets/ComboBox.h>
#include <eacp/UI/Widgets/ListBox.h>
#include <eacp/UI/Widgets/PopupMenu.h>
#include <eacp/UI/Widgets/Tabs.h>
#include <eacp/UI/Widgets/Widgets.h>

#include <MakeASound/Validator/Editors.h>

#include <functional>
#include <string>

// Stressor's window (plan.md, "UI (eacp only)"). Everything it shows is the
// GuiModel's (../GuiModel.h, graphics-free and tested without a display): the
// widgets here draw it and forward what the user does, and the app's timer
// calls MainWindow::poll(), which polls the model and redraws what changed.
namespace MakeASound::Stressor::UI
{

namespace Widgets = eacp::UI;

// The scanned plugins: name, format, vendor, version. Selecting a row picks
// the plugin.
struct PluginRows final : Widgets::ListBoxModel
{
    explicit PluginRows(GuiModel& modelToUse);

    int getNumRows() override;
    void paintRow(Widgets::Graphics& g,
                  int row,
                  const Widgets::Rect& bounds,
                  bool selected) override;
    void paintCell(Widgets::Graphics& g,
                   int row,
                   int column,
                   const Widgets::Rect& bounds,
                   bool selected) override;
    void selectedRowChanged(int row) override;

    GuiModel& model;
};

// The runs: plugin, status, tests done of planned, duration.
struct RunRows final : Widgets::ListBoxModel
{
    explicit RunRows(GuiModel& modelToUse);

    int getNumRows() override;
    void paintRow(Widgets::Graphics& g,
                  int row,
                  const Widgets::Rect& bounds,
                  bool selected) override;
    void paintCell(Widgets::Graphics& g,
                   int row,
                   int column,
                   const Widgets::Rect& bounds,
                   bool selected) override;
    void selectedRowChanged(int row) override;

    GuiModel& model;
};

// The selected run's tests: test, status, duration, seed. A right-click opens
// the row's menu (onMenu).
struct TestRows final : Widgets::ListBoxModel
{
    explicit TestRows(GuiModel& modelToUse);

    int getNumRows() override;
    void paintRow(Widgets::Graphics& g,
                  int row,
                  const Widgets::Rect& bounds,
                  bool selected) override;
    void paintCell(Widgets::Graphics& g,
                   int row,
                   int column,
                   const Widgets::Rect& bounds,
                   bool selected) override;
    void selectedRowChanged(int row) override;
    void rowClicked(int row, const Widgets::MouseEvent& event) override;

    GuiModel& model;
    std::function<void(const Widgets::MouseEvent&)> onMenu =
        [](const Widgets::MouseEvent&) {};
};

// Lines of text, one a row, from wherever `source` says: the log, or the
// selected test's messages.
struct TextRows final : Widgets::ListBoxModel
{
    int getNumRows() override;
    void paintRow(Widgets::Graphics& g,
                  int row,
                  const Widgets::Rect& bounds,
                  bool selected) override;

    std::function<const Vector<std::string>&()> source;
};

// Where the plugin to validate comes from: a scan (the default folders, or a
// folder picked) listed with its filter, a plugin opened through the picker,
// one dropped anywhere on the panel, or the command line.
class PluginPanel final
    : public Widgets::Component
    , public Widgets::FileDropTarget
{
public:
    explicit PluginPanel(GuiModel& modelToUse);

    // Reads the list, the selection and the chosen plugin from the model.
    void refresh();

    // A scan or an open began: the window shows its log.
    std::function<void()> onScanStarted = [] {};

    void paint(Widgets::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrop(const Vector<std::string>& files) override;
    void fileDragEnter(const Vector<std::string>& files, Widgets::Point) override;
    void fileDragExit(const Vector<std::string>& files) override;
    void filesDropped(const Vector<std::string>& files,
                      Widgets::Point position) override;

private:
    void openPlugin();
    void scanFolder();
    void open(const std::string& path);

    GuiModel& model;

    Widgets::Label heading {"Plugin"};
    Widgets::Label chosen;
    Widgets::Button scan {"Scan"};
    Widgets::Button forceScan {"Force scan"};
    Widgets::Button scanFolderButton {"Scan folder\xE2\x80\xA6"};
    Widgets::TextEditor filter;
    Widgets::ListBox scanList;
    PluginRows scanRows {model};
    Widgets::Label scanHint {"Scan, open or drop a plugin"};
    Widgets::Button openButton {"Open plugin\xE2\x80\xA6"};
    Widgets::Label dropHint {"or drop a plugin on this panel"};

    bool dragOver = false;
    int shownSelection = -1;
};

// Results: the selected run's tests, the selected test's messages under them,
// and the repro, rerun and report buttons.
class ResultsPage final : public Widgets::Component
{
public:
    explicit ResultsPage(GuiModel& modelToUse);

    void refresh();

    // Live durations of running tests.
    void repaintRows();

    void resized() override;
    void paintOverChildren(Widgets::Graphics& g) override;

private:
    void copyRepro();
    void rerunTest();
    void saveReport();
    void showRowMenu(const Widgets::MouseEvent& event);

    GuiModel& model;

    Widgets::ListBox tests;
    TestRows testRows {model};
    Widgets::ListBox details;
    TextRows detailRows;
    Vector<std::string> detailLines;
    Widgets::Button copy {"Copy repro command"};
    Widgets::Button rerun {"Rerun test"};
    Widgets::Button save {"Save report\xE2\x80\xA6"};
    Widgets::PopupMenu rowMenu;
    bool copyEnabled = true;
    bool rerunEnabled = true;
    bool saveEnabled = true;
};

class MainWindow final : public Widgets::Component
{
public:
    // `editors` is what the editor tests open editors with (the executable's
    // editorSupport()). The request's plugin, if any, is opened at once.
    explicit MainWindow(const GuiRequest& request,
                        Validator::EditorSupport editors = {});

    // How often the app calls poll().
    static constexpr int pollHz = 30;

    // The app's timer, about 30 times a second, on the message thread: polls
    // the model (its scans and its run), then redraws what changed. Never
    // blocks.
    void poll();

    GuiModel& getModel();

    // Shows the Results (0) or the Log (1) tab.
    void showTab(int index);

    void paint(Widgets::Graphics& g) override;
    void paintOverChildren(Widgets::Graphics& g) override;
    void resized() override;

private:
    void layoutTopBar(Widgets::Rect area);
    void refresh();
    void refreshButtons();
    void scrollLogToEnd();
    void showOptions();
    void startRun();
    void stopRun();

    GuiModel model;
    int seenRevision = -1;
    int seenLogLines = 0;
    const void* seenLog = nullptr;

    // The top bar.
    Widgets::Button run {"Run"};
    Widgets::Button stop {"Stop"};
    Widgets::ComboBox strictness;
    Widgets::TextEditor seed;
    Widgets::Button options {"Options\xE2\x80\xA6"};
    ProgressBar progress;
    bool runEnabled = false;
    bool stopEnabled = false;

    PluginPanel pluginPanel {model};

    // The runs, one plugin each, in progress and finished.
    Widgets::Label runsHeading {"Runs"};
    Widgets::ListBox runs;
    RunRows runRows {model};
    Widgets::Label runsHint {"No runs yet: pick a plugin and press Run"};

    // The selected run: its tests, and its log.
    Widgets::TabbedComponent details;
    ResultsPage results {model};
    Widgets::ListBox logView;
    TextRows logRows;

    Widgets::Label status;
    Widgets::PopupMenu optionsMenu;
};

} // namespace MakeASound::Stressor::UI
