#include "EditorGeometry.h"

namespace MakeASound
{

EditorSize toEditorSize(eacp::Graphics::Point point) noexcept
{
    return roundedEditorSize(point.x, point.y);
}

EditorSize toEditorSize(const eacp::Graphics::Rect& rect) noexcept
{
    return roundedEditorSize(rect.w, rect.h);
}

eacp::Graphics::Point toPoint(EditorSize size) noexcept
{
    return {static_cast<float>(size.width), static_cast<float>(size.height)};
}

} // namespace MakeASound
