#include "EditorWindow.h"
#include "../UI/GenericEditor.h"
#include "../UI/EditorGeometry.h"

namespace MakeASound::Standalone
{
namespace Graphics = eacp::Graphics;

OwningPointer<Editor> createWindowEditor(Plugin& plugin)
{
    if (plugin.hasEditor())
        if (auto editor = plugin.createEditor())
            return editor;

    return EA::makeOwned<GenericEditor>(plugin);
}

Graphics::WindowOptions editorWindowOptions(const Editor& editor, std::string title)
{
    auto constraints = editor.constraints();
    auto size = constraints.constrain(editor.initialSize());

    auto options = Graphics::WindowOptions {};
    options.title = std::move(title);
    options.width = size.width;
    options.height = size.height;
    options.minWidth = constraints.minimum.width;
    options.minHeight = constraints.minimum.height;

    options.sizeConstraint = [constraints](const Graphics::ResizeRequest& request)
    { return toPoint(constraints.constrain(toEditorSize(request.size))); };

    if (constraints.aspectRatio.width > 0 && constraints.aspectRatio.height > 0)
        options.allowsFullScreen = false;

    if (!constraints.resizable)
        removeResizable(options);

    return options;
}

void removeResizable(Graphics::WindowOptions& options)
{
    options.flags.eraseIf([](Graphics::WindowFlags flag)
                          { return flag == Graphics::WindowFlags::Resizable; });
}

} // namespace MakeASound::Standalone
