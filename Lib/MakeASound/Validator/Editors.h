#pragma once

#include "../Hosting/HostedPlugin.h"

#include <functional>
#include <string>

namespace MakeASound::Validator
{

// A plugin's editor on screen, in a window of its own. Destroying it takes the
// editor out of the window (onRemoved, setHost(nullptr)), closes the window and
// destroys the editor, in that order. Message thread.
class EditorWindow
{
public:
    virtual ~EditorWindow() = default;
};

// Puts `editor` in a window of its own titled `title`, attached (setHost,
// onAttached) and shown without taking the focus, and owns both from then on.
// Null when no window could be opened. Message thread.
using EditorWindowFactory = std::function<OwningPointer<EditorWindow>(
    OwningPointer<Editor> editor, const std::string& title)>;

// What the editor tests open editors with. Like the hosting library, the
// validator draws nothing and links no graphics: a tool that runs the editor
// tests links MakeASoundHostedEditor and eacp's graphics and supplies both
// halves, the factory every plugin is loaded with (HostInfo::editors, which
// makes its editor: hostedEditors()) and the windows to show one in. Without
// both, as on a machine with no display, every plugin is treated as one with no
// editor, which is how pluginval treats a plugin that has none: the tests that
// only open an editor pass having opened nothing, and the rest run without one.
struct EditorSupport
{
    Hosting::HostedEditorFactory editors = {};
    EditorWindowFactory windows = {};

    // Why editors cannot be shown, logged by the editor tests when `editors` or
    // `windows` is missing; a generic reason when empty.
    std::string unavailableReason = {};

    bool available() const noexcept { return editors && windows; }

    // unavailableReason, or the generic one.
    std::string whyUnavailable() const;
};

} // namespace MakeASound::Validator
