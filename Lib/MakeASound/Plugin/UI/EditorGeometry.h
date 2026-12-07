#pragma once

// Internal: eacp geometry to and from EditorSize. No public header includes it.

#include "../Core/Editor.h"

#include <eacp/Graphics/Primitives/Primitives.h>

namespace MakeASound
{

EditorSize toEditorSize(eacp::Graphics::Point point) noexcept;
EditorSize toEditorSize(const eacp::Graphics::Rect& rect) noexcept;

eacp::Graphics::Point toPoint(EditorSize size) noexcept;

} // namespace MakeASound
