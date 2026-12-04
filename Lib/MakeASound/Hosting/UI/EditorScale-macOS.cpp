#include "EditorScale.h"

namespace MakeASound::Hosting::EditorScale
{

// Sizes are points on macOS: AppKit scales the backing store itself.
float scaleFor(eacp::Graphics::NativeChildSurface*, void*) noexcept
{
    return 1.f;
}

void watchScale(eacp::Graphics::NativeChildSurface&, std::function<void()>)
{
}

} // namespace MakeASound::Hosting::EditorScale
