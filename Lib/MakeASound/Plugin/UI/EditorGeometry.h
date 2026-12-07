#pragma once

// Internal: eacp geometry to and from EditorSize. Header-only, so the hosted
// editors use it without MakeASoundPluginUI; no public header includes it.

#include "../Core/Editor.h"

#include <eacp/Graphics/Primitives/Primitives.h>

namespace MakeASound
{

inline EditorSize toEditorSize(eacp::Graphics::Point point) noexcept
{
    return roundedEditorSize(point.x, point.y);
}

inline EditorSize toEditorSize(const eacp::Graphics::Rect& rect) noexcept
{
    return roundedEditorSize(rect.w, rect.h);
}

inline eacp::Graphics::Point toPoint(EditorSize size) noexcept
{
    return {static_cast<float>(size.width), static_cast<float>(size.height)};
}

inline eacp::Graphics::Rect toRect(EditorSize size) noexcept
{
    return {
        0.f, 0.f, static_cast<float>(size.width), static_cast<float>(size.height)};
}

} // namespace MakeASound
