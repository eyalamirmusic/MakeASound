#include "Gui.h"
#include "GuiPlatform.h"
#include "MainWindow.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/Threads/Timer.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Graphics/Graphics.h>
#include <eacp/UI/Host/ComponentHost.h>

namespace MakeASound::MSValidator::UI
{

namespace
{
eacp::Graphics::WindowOptions windowOptions()
{
    auto options = eacp::Graphics::WindowOptions();
    options.title = "MSValidator";
    options.width = 1100;
    options.height = 700;
    options.minWidth = 760;
    options.minHeight = 460;
    return options;
}

// The app run<T> builds on the loop's first tick and destroys after it: the
// window, its component tree and the timer that polls it.
struct GuiApp
{
    GuiApp(const GuiRequest& request, const Validator::EditorSupport& editors)
        : content(request, editors)
    {
        // The embedded Info.plist says LSUIElement, for the command line and the
        // workers; a window wants the Dock icon and the app switcher.
        eacp::Apps::setDockIconVisible(true);

        root.setRootComponent(content);
        window.setContentView(root);
        window.toFront();
    }

    MainWindow content;
    Widgets::ComponentHost root;
    eacp::Graphics::Window window {windowOptions()};

    eacp::Threads::Timer poller {[this] { content.poll(); }, MainWindow::pollHz};
};

// Headless, eacp makes windows nobody sees, on every platform, and the app
// would wait for a close that never comes; the rest is the platform's.
std::string whyNoWindowHere()
{
    if (eacp::Apps::getAppEnvironment().headless)
        return "eacp is headless (EACP_HEADLESS=1)";

    return whyNoWindow();
}
} // namespace

bool canShowWindow()
{
    return whyNoWindowHere().empty();
}

int runGui(const GuiRequest& request, const Validator::EditorSupport& editors)
{
    if (const auto why = whyNoWindowHere(); !why.empty())
    {
        eacp::Console::printError("MSValidator gui: no window can show here: "
                                  + why);
        return 1;
    }

    releaseOwnConsole();
    return eacp::Apps::run<GuiApp>(request, editors);
}

} // namespace MakeASound::MSValidator::UI
