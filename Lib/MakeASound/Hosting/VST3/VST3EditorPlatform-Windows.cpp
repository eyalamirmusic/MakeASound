#include "../../Plugin/VST3/VST3Common.h"
#include "HostedVST3Editor.h"

#include <pluginterfaces/gui/iplugviewcontentscalesupport.h>

namespace MakeASound::Hosting::VST3EditorPlatform
{

Steinberg::FIDString viewType() noexcept
{
    return Steinberg::kPlatformTypeHWND;
}

void announceBeforeAttach(Steinberg::IPlugView&) noexcept
{
}

// The only way a plugin learns the scale on Windows.
void announceScale(Steinberg::IPlugView& view, float scale) noexcept
{
    if (auto support =
            Steinberg::FUnknownPtr<Steinberg::IPlugViewContentScaleSupport>(&view))
        support->setContentScaleFactor(scale);
}

} // namespace MakeASound::Hosting::VST3EditorPlatform
