#include "FallbackMessage.h"

namespace Visualizer
{

MakeASound::OwningPointer<eacp::Graphics::View> makeFallbackMessage()
{
    auto view = EA::makeOwned<eacp::Graphics::View>();
    view->setIgnoresMouseEvents(true);
    return view;
}

} // namespace Visualizer
