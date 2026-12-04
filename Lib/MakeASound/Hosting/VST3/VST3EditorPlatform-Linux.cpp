#include "../../Plugin/VST3/VST3Common.h"
#include "HostedVST3Editor.h"

#include <pluginterfaces/gui/iplugviewcontentscalesupport.h>

namespace MakeASound::Hosting::VST3EditorPlatform
{

Steinberg::FIDString viewType() noexcept
{
    return Steinberg::kPlatformTypeX11EmbedWindowID;
}

void announceBeforeAttach(Steinberg::IPlugView&) noexcept
{
}

// As on Windows, the only way a plugin learns the scale.
void announceScale(Steinberg::IPlugView& view, float scale) noexcept
{
    if (auto support =
            Steinberg::FUnknownPtr<Steinberg::IPlugViewContentScaleSupport>(&view))
        support->setContentScaleFactor(scale);
}

} // namespace MakeASound::Hosting::VST3EditorPlatform
