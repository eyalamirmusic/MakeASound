#include "StandaloneApp.h"
#include "ScreenPages.h"

#include <eacp/Graphics/Window/Window.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Timer.h>

#include <memory>
#include <optional>
#include <string>

namespace MakeASound::Standalone
{
namespace Graphics = eacp::Graphics;

namespace
{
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
// on-screen one is later. The panel exists only while shown. The pages come
// first, so the views holding their frames go before them.
struct StandaloneApp::Shell
{
    explicit Shell(StandaloneHost& hostToUse);
    ~Shell();

    void openSettings();
    void closeSettings();

    StandaloneHost& host;
    std::string pluginName {host.plugin().name()};

    std::optional<EditorPage> editorPage;
    SettingsPage settings;

    OwningPointer<Editor> editor = createEditor(host);
    Screen screen;
    OwningPointer<Graphics::Window> window;

    ScreenHost editorHost;

    // What a deferred close checks: main() can run twice in one process (on
    // Android), and what it queued outlives the first shell.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    // Reopens a picked MIDI port plugged back in. Last, so it stops first.
    eacp::Threads::Timer pollTimer {[this] { pollHost(settings.panel(), host); },
                                    pollHz};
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
    editorPage.emplace(*editor);
    editorPage->bar().label(pluginName, "Settings", [this] { openSettings(); });
    screen.show(editorPage->view());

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

void StandaloneApp::Shell::openSettings()
{
    if (settings.panel() != nullptr)
        return;

    auto panel = createSettings(host, touchOptions(host.busLayout()));
    panel->addAction("Reset Plugin to Defaults", [this] { host.resetPlugin(); });
    panel->addAction("Reset Audio / MIDI Settings",
                     [this] { resetAudioAndMidi(settings.panel(), host); });

    // Done is in the panel's own tree, so the panel goes once its click is over.
    auto& shown = settings.open(
        std::move(panel),
        [](const Graphics::Rect& area) { return area; },
        [this, weak = std::weak_ptr<bool>(alive)]
        {
            eacp::Threads::callAsync(
                [this, weak]
                {
                    if (weak.lock())
                        closeSettings();
                });
        });

    screen.show(shown);
}

void StandaloneApp::Shell::closeSettings()
{
    if (settings.panel() == nullptr)
        return;

    screen.show(editorPage->view());
    settings.close();
}

} // namespace MakeASound::Standalone
