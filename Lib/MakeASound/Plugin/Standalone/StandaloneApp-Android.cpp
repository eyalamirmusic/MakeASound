#include "StandaloneApp.h"

#include <eacp/Graphics/Window/Window.h>
#include <eacp/UI/UI.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Timer.h>
#include <eacp/Core/Utils/Logging.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace MakeASound::Standalone
{
namespace Graphics = eacp::Graphics;
namespace Widgets = eacp::UI;

namespace
{
constexpr auto barHeight = 56.f;
constexpr auto barPadding = 8.f;
constexpr auto buttonWidth = 110.f;
constexpr auto settingsTitle = "Audio / MIDI Settings";

// The largest size the editor allows inside the area: a fixed editor its own,
// a resizable one the area fitted to its ratio and bounds.
EditorSize fitEditor(const Editor& editor, const Graphics::Rect& area)
{
    auto rule = editor.constraints();

    if (!rule.resizable)
        return rule.constrain(editor.initialSize());

    auto width = static_cast<double>(area.w);
    auto height = static_cast<double>(area.h);

    if (rule.aspectRatio.width > 0 && rule.aspectRatio.height > 0)
    {
        auto scale = std::min(width / rule.aspectRatio.width,
                              height / rule.aspectRatio.height);
        width = rule.aspectRatio.width * scale;
        height = rule.aspectRatio.height * scale;
    }

    return rule.constrain(
        {static_cast<int>(std::floor(width)), static_cast<int>(std::floor(height))});
}

Graphics::Rect centreEditor(const Editor& editor, const Graphics::Rect& area)
{
    auto size = fitEditor(editor, area);
    auto width = static_cast<float>(size.width);
    auto height = static_cast<float>(size.height);

    return {area.x + std::max(0.f, (area.w - width) * 0.5f),
            area.y + std::max(0.f, (area.h - height) * 0.5f),
            width,
            height};
}

class Bar final : public Widgets::Component
{
public:
    Bar()
    {
        title.setFontSize(17.f);

        addAndMakeVisible(title);
        addAndMakeVisible(button);
    }

    void paint(Widgets::Graphics& g) override
    {
        g.fillAll(getHostTheme().get(Widgets::ThemeKeys::panel));
    }

    void resized() override
    {
        auto area = getLocalBounds().inset(barPadding);
        button.setBounds(area.removeFromRight(buttonWidth));
        area.removeFromRight(barPadding);
        title.setBounds(area);
    }

    Widgets::Label title;
    Widgets::Button button;
};

// A host's own tree under a bar, as that host's new root. An Android window has
// one presenting surface, so the bar cannot be a ComponentHost of its own beside
// the editor's: it is drawn inside whichever host is showing.
class Framed final : public Widgets::Component
{
public:
    using Placement = std::function<Graphics::Rect(const Graphics::Rect&)>;

    Framed(Widgets::Component& contentToUse, Placement placementToUse)
        : content(contentToUse)
        , placement(std::move(placementToUse))
    {
        addAndMakeVisible(bar);
        addAndMakeVisible(content);
    }

    void paint(Widgets::Graphics& g) override
    {
        g.fillAll(getHostTheme().get(Widgets::ThemeKeys::background));
    }

    void resized() override
    {
        auto area = getLocalBounds();
        bar.setBounds(area.removeFromTop(barHeight));
        content.setBounds(placement(area));
    }

    Bar bar;

private:
    Widgets::Component& content;
    Placement placement;
};

// Puts the bar into the host's tree, or does nothing for a view that is no
// ComponentHost, which then fills the screen with no way to the settings.
void frame(std::optional<Framed>& framed,
           Graphics::View& view,
           Framed::Placement placement)
{
    auto* host = dynamic_cast<Widgets::ComponentHost*>(&view);
    auto* root = host != nullptr ? host->getRootComponent() : nullptr;

    if (root == nullptr)
        return;

    framed.emplace(*root, std::move(placement));
    host->setRootComponent(*framed);
}

// The window's content: the editor's view, with the settings panel over it while
// they are shown, each over the whole window, since only one view can present
// and its surface is the whole window's. Each host keeps its tree in the safe
// area.
class Screen final : public Graphics::View
{
public:
    void resized() override
    {
        for (auto* view: getSubviews())
            view->setBounds(getLocalBounds());
    }
};

// The screen is the size the system gives it, so a request is refused; the
// editor draws no grip, since there is nothing to drag.
struct ScreenHost final : EditorHost
{
    bool resizeEditor(EditorSize) override { return false; }
    bool drawsResizeHandle() const override { return true; }
};

SettingsPanelOptions touchOptions(const BusLayout& layout)
{
    auto options = SettingsPanelOptions::forLayout(layout);
    options.touch = true;
    return options;
}
} // namespace

// Android's shell: one window, one screen. The editor under a bar whose button
// shows the settings panel in its place, the panel ending in the two resets the
// desktop keeps in its menu bar. The panel exists only while shown. The frames
// come first, so the hosts holding them as their roots go before them.
struct StandaloneApp::Shell
{
    explicit Shell(StandaloneHost& hostToUse);
    ~Shell();

    void openSettings();
    void closeSettings();
    void label(Framed& framed,
               const std::string& title,
               const std::string& button,
               std::function<void()> onClick);

    StandaloneHost& host;
    std::string pluginName {host.plugin().name()};

    std::optional<Framed> editorFrame;
    std::optional<Framed> panelFrame;

    OwningPointer<Editor> editor = createEditor(host);
    OwningPointer<SettingsPanel> panel;
    Screen screen;
    OwningPointer<Graphics::Window> window;

    ScreenHost editorHost;

    // What a deferred close checks: main() can run twice in one process, and
    // what it queued outlives the first shell.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    // Reopens a picked MIDI port plugged back in. Last, so it stops first.
    eacp::Threads::Timer pollTimer {[this] { pollHost(panel, host); }, pollHz};
};

StandaloneApp::StandaloneApp()
{
    host.start();
    shell = EA::makeOwned<Shell>(host);
}

StandaloneApp::~StandaloneApp() = default;

StandaloneApp::Shell::Shell(StandaloneHost& hostToUse)
    : host(hostToUse)
{
    auto centred = [this](const Graphics::Rect& area)
    { return centreEditor(*editor, area); };

    frame(editorFrame, editor->view(), centred);

    if (editorFrame)
        label(*editorFrame, pluginName, "Settings", [this] { openSettings(); });
    else
        eacp::LOG("Standalone: the editor is no ComponentHost, so it has no bar");

    screen.addSubview(editor->view());

    auto options = Graphics::WindowOptions {};
    options.title = pluginName;

    window = EA::makeOwned<Graphics::Window>(options);
    window->setContentView(screen);
    editor->setHost(&editorHost);
    editor->onAttached();
}

StandaloneApp::Shell::~Shell()
{
    editor->onRemoved();
    editor->setHost(nullptr);
}

void StandaloneApp::Shell::label(Framed& framed,
                                 const std::string& title,
                                 const std::string& button,
                                 std::function<void()> onClick)
{
    framed.bar.title.setText(title);
    framed.bar.button.setText(button);
    framed.bar.button.onClick = std::move(onClick);
}

// The editor leaves first, so its surface is free for the panel arriving.
void StandaloneApp::Shell::openSettings()
{
    if (panel != nullptr)
        return;

    editor->view().setVisible(false);

    panel = createSettings(host, touchOptions(host.busLayout()));
    panel->addAction("Reset Plugin to Defaults", [this] { host.resetPlugin(); });
    panel->addAction("Reset Audio / MIDI Settings",
                     [this] { resetAudioAndMidi(panel, host); });

    frame(panelFrame, *panel, [](const Graphics::Rect& area) { return area; });

    // Done is in the panel's own tree, so the panel goes once its click is over.
    label(*panelFrame,
          settingsTitle,
          "Done",
          [this, weak = std::weak_ptr<bool>(alive)]
          {
              eacp::Threads::callAsync(
                  [this, weak]
                  {
                      if (weak.lock())
                          closeSettings();
                  });
          });

    screen.addSubview(*panel);
    screen.resized();
}

// The panel leaves first, so its surface is free for the editor arriving.
void StandaloneApp::Shell::closeSettings()
{
    if (panel == nullptr)
        return;

    panel.reset();
    panelFrame.reset();
    editor->view().setVisible(true);
}

} // namespace MakeASound::Standalone
