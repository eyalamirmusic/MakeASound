#include "VoicePanel.h"

#include <eacp/Core/Core.h>
#include <eacp/Graphics/Graphics.h>

namespace VoiceProbe
{
namespace
{
eacp::Graphics::WindowOptions makeOptions()
{
    auto options = eacp::Graphics::WindowOptions {};
    options.width = 620;
    options.height = 360;
    options.minWidth = 420;
    options.minHeight = 320;
    options.title = "MakeASound voice probe";

    return options;
}
} // namespace

struct App
{
    App()
    {
        engine.start();
        panel.refresh();
        window.setContentView(panel);
    }

    VoiceEngine engine;
    VoicePanel panel {engine};

    eacp::Graphics::Window window {makeOptions()};
    eacp::Threads::Timer timer {[this] { panel.refresh(); }, 30};
};

} // namespace VoiceProbe

int main()
{
    return eacp::Apps::run<VoiceProbe::App>();
}
