#pragma once

// Internal to the hosted editors: the eacp view a plugin's native view is
// parented into, which reports its own resizes.

#include "../../Common/Common.h"
#include "../../Plugin/Core/Editor.h"

#include <eacp/Graphics/Window/NativeChildSurface.h>

#include <functional>

namespace MakeASound::Hosting
{

class NativeViewContainer : public eacp::Graphics::NativeChildSurface
{
public:
    explicit NativeViewContainer(EditorSize initialSize)
    {
        setBounds({0.f,
                   0.f,
                   static_cast<float>(initialSize.width),
                   static_cast<float>(initialSize.height)});
    }

    // After the native child was placed over the new bounds.
    std::function<void(int width, int height)> onResized;

    EditorSize size() const
    {
        auto bounds = getLocalBounds();
        return {static_cast<int>(bounds.w), static_cast<int>(bounds.h)};
    }

    // Drops the callbacks, before what they reach goes.
    void disconnect()
    {
        onResized = {};
        onBackingScaleChanged = [](float) {};
    }

    void resized() override
    {
        eacp::Graphics::NativeChildSurface::resized();

        if (!onResized)
            return;

        auto current = size();
        onResized(current.width, current.height);
    }
};

} // namespace MakeASound::Hosting
