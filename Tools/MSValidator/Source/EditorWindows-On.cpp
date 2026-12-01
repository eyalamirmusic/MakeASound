#include "EditorWindows.h"
#include "EditorWindowsPlatform.h"

#include <MakeASound/Hosting/HostedEditor.h>

#include <eacp/Graphics/Graphics.h>

#include <utility>

namespace MakeASound::MSValidator
{

namespace
{
namespace Graphics = eacp::Graphics;

// The editor's window resizes when the plugin asks, as Apps/PluginHost's does.
struct WindowHost final : EditorHost
{
    bool resizeEditor(EditorSize size) override
    {
        if (window == nullptr)
            return false;

        window->setSize(
            {static_cast<float>(size.width), static_cast<float>(size.height)});
        return true;
    }

    bool drawsResizeHandle() const override { return false; }

    Graphics::Window* window = nullptr;
};

// One editor in a window of its own, opened and closed as Apps/PluginHost opens
// and closes its editor window: the view goes in before onAttached(), and
// comes out (onRemoved(), no host) before the window closes and the editor is
// destroyed. Shown without taking the focus from whatever has it.
class ShownEditor final : public Validator::EditorWindow
{
public:
    ShownEditor(OwningPointer<Editor> editorToUse, const std::string& title)
        : editor(std::move(editorToUse))
    {
        const auto size = editor->constraints().constrain(editor->initialSize());

        auto options = Graphics::WindowOptions();
        options.title = title;
        options.width = size.width;
        options.height = size.height;
        options.isPrimary = false;
        options.showInactive = true;

        window = EA::makeOwned<Graphics::Window>(options);
        host.window = window.get();
        editor->setHost(&host);
        window->setContentView(editor->view());
        editor->onAttached();
    }

    ~ShownEditor() override
    {
        editor->onRemoved();
        editor->setHost(nullptr);
        host.window = nullptr;
        window = nullptr;
        editor = nullptr;
    }

private:
    OwningPointer<Editor> editor;
    WindowHost host;
    OwningPointer<Graphics::Window> window;
};
} // namespace

Validator::EditorSupport editorSupport()
{
    auto support = Validator::EditorSupport();
    support.unavailableReason = whyNoEditorWindows();

    if (!support.unavailableReason.empty())
        return support;

    support.editors = Hosting::hostedEditors();
    support.windows = [](OwningPointer<Editor> editor, const std::string& title)
        -> OwningPointer<Validator::EditorWindow>
    {
        if (editor == nullptr)
            return {};

        return EA::makeOwned<ShownEditor>(std::move(editor), title);
    };

    return support;
}

} // namespace MakeASound::MSValidator
