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

using Placement = std::function<Graphics::Rect(const Graphics::Rect&)>;

// The largest size the editor allows inside the area: a fixed editor its own,
// a resizable one the area fitted to its ratio and bounds. The minimum wins
// when the area is smaller, and the screen then clips the editor.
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

// Across the top of the screen: what is showing, and the button that swaps it.
class Bar final : public Widgets::Component
{
public:
    Bar()
    {
        title.setFontSize(17.f);

        addAndMakeVisible(title);
        addAndMakeVisible(button);
    }

    void label(const std::string& text,
               const std::string& buttonText,
               std::function<void()> onClick)
    {
        title.setText(text);
        button.setText(buttonText);
        button.onClick = std::move(onClick);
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

private:
    Widgets::Label title;
    Widgets::Button button;
};

// A host's own tree under the bar, as that host's new root, which the host keeps
// in the safe area. A window may have one presenting surface (Android's), so
// the bar is drawn inside the tree showing rather than in a host beside it.
class Framed final : public Widgets::Component
{
public:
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

// Puts the bar into the host's tree; false for a view that is no ComponentHost.
bool frame(std::optional<Framed>& framed, Graphics::View& view, Placement placement)
{
    auto* host = dynamic_cast<Widgets::ComponentHost*>(&view);
    auto* root = host != nullptr ? host->getRootComponent() : nullptr;

    if (root == nullptr)
        return false;

    framed.emplace(*root, std::move(placement));
    host->setRootComponent(*framed);
    return true;
}

// An editor that is no ComponentHost cannot take the bar into its tree, so the
// bar gets a host of its own above it. Where the window has one presenting
// surface, that works only for an editor that presents none.
class OwnBarPage final : public Graphics::View
{
public:
    OwnBarPage(Graphics::View& editorToUse, Placement placementToUse)
        : editor(editorToUse)
        , placement(std::move(placementToUse))
    {
        barHost.setFontPointSize(17.f);
        barHost.setRootComponent(bar);

        addSubview(barHost);
        addSubview(editor);
    }

    void paint(Graphics::Context& context) override
    {
        context.setColor(
            Widgets::defaultTheme().get(Widgets::ThemeKeys::background));
        context.fillRect(getLocalBounds());
    }

    void resized() override
    {
        auto area = getLocalBounds().inset(getSafeAreaInsets());
        barHost.setBounds(area.removeFromTop(barHeight));
        editor.setBounds(placement(area));
    }

    void safeAreaInsetsChanged() override { resized(); }

    Bar bar;

private:
    Graphics::View& editor;
    Placement placement;
    Widgets::ComponentHost barHost;
};

// The window's content: one page at a time, filling it. A page not showing is
// out of the tree, since hidden views still take input, and goes before the
// next arrives, so a surface it held is free for that one.
class Screen final : public Graphics::View
{
public:
    void show(Graphics::View& page)
    {
        if (shown != nullptr)
            removeSubview(*shown);

        shown = &page;
        addSubview(page);
        page.setBounds(getLocalBounds());
    }

    void resized() override
    {
        if (shown != nullptr)
            shown->setBounds(getLocalBounds());
    }

private:
    Graphics::View* shown = nullptr;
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

// iOS's and Android's shell: one window, one screen. The editor under a bar
// whose button shows the settings panel in its place, the panel ending in the
// two resets the desktop keeps in its menu bar. No typing keyboard; an
// on-screen one is later. The panel exists only while shown. The frames and the
// page come first, so the views holding them go before them.
struct StandaloneApp::Shell
{
    explicit Shell(StandaloneHost& hostToUse);
    ~Shell();

    Graphics::View& editorPage();
    void openSettings();
    void closeSettings();

    StandaloneHost& host;
    std::string pluginName {host.plugin().name()};

    std::optional<Framed> editorFrame;
    std::optional<Framed> panelFrame;
    std::optional<OwnBarPage> ownBarPage;

    OwningPointer<Editor> editor = createEditor(host);
    OwningPointer<SettingsPanel> panel;
    Screen screen;
    OwningPointer<Graphics::Window> window;

    ScreenHost editorHost;

    // What a deferred close checks: main() can run twice in one process (on
    // Android), and what it queued outlives the first shell.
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

    auto& bar = frame(editorFrame, editor->view(), centred)
                    ? editorFrame->bar
                    : ownBarPage.emplace(editor->view(), centred).bar;

    if (ownBarPage)
        eacp::LOG("Standalone: the editor is no ComponentHost; the bar has its own");

    bar.label(pluginName, "Settings", [this] { openSettings(); });
    screen.show(editorPage());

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

Graphics::View& StandaloneApp::Shell::editorPage()
{
    if (ownBarPage)
        return *ownBarPage;

    return editor->view();
}

void StandaloneApp::Shell::openSettings()
{
    if (panel != nullptr)
        return;

    panel = createSettings(host, touchOptions(host.busLayout()));
    panel->addAction("Reset Plugin to Defaults", [this] { host.resetPlugin(); });
    panel->addAction("Reset Audio / MIDI Settings",
                     [this] { resetAudioAndMidi(panel, host); });

    frame(panelFrame, *panel, [](const Graphics::Rect& area) { return area; });

    // Done is in the panel's own tree, so the panel goes once its click is over.
    panelFrame->bar.label(settingsTitle,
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

    screen.show(*panel);
}

void StandaloneApp::Shell::closeSettings()
{
    if (panel == nullptr)
        return;

    screen.show(editorPage());
    panel.reset();
    panelFrame.reset();
}

} // namespace MakeASound::Standalone
