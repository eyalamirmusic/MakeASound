#pragma once

#include <MakeASound/Common/Common.h>

#include <eacp/Graphics/View/View.h>

namespace Visualizer
{

// What the editor shows without a GPU. Blank on Linux, where only a GPU view reaches
// the window.
MakeASound::OwningPointer<eacp::Graphics::View> makeFallbackMessage();

} // namespace Visualizer
