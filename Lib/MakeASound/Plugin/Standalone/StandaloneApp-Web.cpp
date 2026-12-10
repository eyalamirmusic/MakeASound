#include "StandaloneApp.h"
#include "ScreenPages.h"
#include "TypingKeyboard.h"

#include <eacp/Graphics/Window/Window.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Timer.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

namespace MakeASound::Standalone
{
namespace Graphics = eacp::Graphics;

// The web's shell: the mobile shell's one screen, since every window is a
// canvas of its own and a page draws no menu bar, with the desktop's typing
// keyboard toggled from the bar. A page is never closed, only reloaded, so the
// plugin's state is saved whenever it changed rather than at quit.
struct StandaloneApp::Shell
{
    explicit Shell(StandaloneHost& hostToUse);
    ~Shell();

    struct KeyRouter : Graphics::WindowInputListener
    {
        explicit KeyRouter(Shell& shellToUse)
            : shell(shellToUse)
        {
        }

        void windowKeyEvent(const Graphics::KeyEvent& event) override
        {
            shell.typeKey(event);
        }

        void windowActivationChanged(bool isKey) override
        {
            if (!isKey)
                shell.typing.allNotesOff();
        }

        Shell& shell;
    };

    struct PageHost : ScreenHost
    {
        explicit PageHost(Shell& shellToUse)
            : shell(shellToUse)
        {
        }

        bool unhandledKey(const Graphics::KeyEvent& key) override
        {
            shell.typeKey(key);
            return true;
        }

        Shell& shell;
    };

    void typeKey(const Graphics::KeyEvent& event);
    void setTyping(bool enabled);
    void openSettings();
    void closeSettings();
    void tick();

    StandaloneHost& host;
    std::string pluginName {host.plugin().name()};

    TypingKeyboard typing {[this](auto& event) { return host.injectMidi(event); }};
    bool typingEnabled = host.hasMidiInput();

    std::string savedState = host.wrapper().saveState(StateContext::Session);

    std::optional<EditorPage> editorPage;
    SettingsPage settings;

    OwningPointer<Editor> editor = createEditor(host);
    Screen screen;
    OwningPointer<Graphics::Window> window;

    KeyRouter keys {*this};
    PageHost editorHost {*this};

    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    // Last, so it stops first.
    eacp::Threads::Timer pollTimer {[this] { tick(); }, pollHz};
};

StandaloneApp::StandaloneApp()
{
    host.start();
    shell = EA::makeOwned<Shell>(host);
}

StandaloneApp::~StandaloneApp() = default;

// Sized for a page that leaves the canvas alone; the app's own page sizes it.
StandaloneApp::Shell::Shell(StandaloneHost& hostToUse)
    : host(hostToUse)
{
    editorPage.emplace(*editor);

    auto& bar = editorPage->bar();
    bar.label(pluginName, "Settings", [this] { openSettings(); });

    if (host.hasMidiInput())
        bar.toggle("Computer MIDI Keyboard",
                   typingEnabled,
                   [this](bool enabled) { setTyping(enabled); });

    screen.show(editorPage->view());

    auto size = editor->constraints().constrain(editor->initialSize());

    auto options = Graphics::WindowOptions {};
    options.title = pluginName;
    options.width = size.width;
    options.height = size.height + static_cast<int>(barHeight);

    window = EA::makeOwned<Graphics::Window>(options);
    window->setContentView(screen);
    window->events.input.addListener(keys);
    editor->setHost(&editorHost);
    editor->onAttached();
}

StandaloneApp::Shell::~Shell()
{
    window->events.input.removeListener(keys);

    editor->onRemoved();
    editor->setHost(nullptr);
}

void StandaloneApp::Shell::typeKey(const Graphics::KeyEvent& event)
{
    if (typingEnabled)
        typing.key(event);
}

void StandaloneApp::Shell::setTyping(bool enabled)
{
    typingEnabled = enabled;

    if (!typingEnabled)
        typing.allNotesOff();
}

void StandaloneApp::Shell::openSettings()
{
    if (settings.panel() != nullptr)
        return;

    auto panel =
        createSettings(host, SettingsPanelOptions::forLayout(host.busLayout()));
    panel->addAction("Reset Plugin to Defaults", [this] { host.resetPlugin(); });
    panel->addAction("Reset Audio / MIDI Settings",
                     [this] { resetAudioAndMidi(settings.panel(), host); });

    auto width = static_cast<float>(panel->preferredWidth());

    auto column = [width](const Graphics::Rect& area)
    {
        auto shown = std::min(width, area.w);
        return Graphics::Rect {
            area.x + (area.w - shown) * 0.5f, area.y, shown, area.h};
    };

    // Done is in the panel's own tree, so the panel goes once its click is over.
    auto& shown = settings.open(std::move(panel),
                                column,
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

void StandaloneApp::Shell::tick()
{
    pollHost(settings.panel(), host);

    auto state = host.wrapper().saveState(StateContext::Session);

    if (state == savedState)
        return;

    savedState = std::move(state);
    host.saveSettings();
}

} // namespace MakeASound::Standalone
