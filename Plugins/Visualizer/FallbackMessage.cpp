#include "FallbackMessage.h"

#include <eacp/Graphics/Graphics.h>

namespace Visualizer
{
namespace
{
struct FallbackMessage final : eacp::Graphics::View
{
    FallbackMessage() { setIgnoresMouseEvents(true); }

    void paint(eacp::Graphics::Context& context) override
    {
        auto bounds = getLocalBounds();
        context.setColor(eacp::Graphics::Color {0.03f, 0.03f, 0.05f});
        context.fillRect(bounds);
        context.setColor(eacp::Graphics::Color::white(0.6f));
        context.drawText("The visualizer needs a GPU, and none is available.",
                         {16.f, bounds.h * 0.5f},
                         font);
    }

    eacp::Graphics::Font font {eacp::Graphics::FontOptions {}.withSize(14.f)};
};
} // namespace

MakeASound::OwningPointer<eacp::Graphics::View> makeFallbackMessage()
{
    return EA::makeOwned<FallbackMessage>();
}

} // namespace Visualizer
