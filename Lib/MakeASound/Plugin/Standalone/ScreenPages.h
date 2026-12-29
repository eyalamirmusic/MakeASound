#pragma once

#include "SettingsPanel.h"
#include "../Core/Editor.h"

#include <eacp/Graphics/View/View.h>
#include <eacp/UI/UI.h>

#include <functional>
#include <optional>
#include <string>

namespace MakeASound::Standalone
{

// The pieces of a one-window shell (StandaloneApp-Mobile.cpp, -Web.cpp): pages
// that fill the window one at a time, each under a bar whose button swaps it.

using Placement = std::function<eacp::Graphics::Rect(const eacp::Graphics::Rect&)>;

inline constexpr auto barHeight = 56.f;

// The editor at the largest size it allows inside the area, centred in it.
eacp::Graphics::Rect centreEditor(const Editor& editor,
                                  const eacp::Graphics::Rect& area);

// Across the top of a page: what is showing, the button that swaps it and,
// once given a label, a checkbox beside the button.
class Bar final : public eacp::UI::Component
{
public:
    Bar();

    void label(const std::string& text,
               const std::string& buttonText,
               std::function<void()> onClick);

    void toggle(const std::string& text,
                bool checked,
                std::function<void(bool)> onChange);

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    eacp::UI::Label title;
    eacp::UI::Checkbox checkbox;
    eacp::UI::Button button;
};

// A host's own tree under the bar, as that host's new root, which the host keeps
// in the safe area. A window may have one presenting surface (Android's), so
// the bar is drawn inside the tree showing rather than in a host beside it.
class Framed final : public eacp::UI::Component
{
public:
    Framed(eacp::UI::Component& contentToUse, Placement placementToUse);

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

    Bar bar;

private:
    eacp::UI::Component& content;
    Placement placement;
};

// Puts the bar into the host's tree; false for a view that is no ComponentHost.
bool frame(std::optional<Framed>& framed,
           eacp::Graphics::View& view,
           Placement placement);

// An editor that is no ComponentHost cannot take the bar into its tree, so the
// bar gets a host of its own above it. Where the window has one presenting
// surface, that works only for an editor that presents none.
class OwnBarPage final : public eacp::Graphics::View
{
public:
    OwnBarPage(eacp::Graphics::View& editorToUse, Placement placementToUse);

    void paint(eacp::Graphics::Context& context) override;
    void resized() override;
    void safeAreaInsetsChanged() override;

    Bar bar;

private:
    eacp::Graphics::View& editor;
    Placement placement;
    eacp::UI::ComponentHost barHost;
};

// The window's content: one page at a time, filling it. A page not showing is
// out of the tree, since hidden views still take input, and goes before the
// next arrives, so a surface it held is free for that one.
class Screen final : public eacp::Graphics::View
{
public:
    void show(eacp::Graphics::View& page);
    void resized() override;

private:
    eacp::Graphics::View* shown = nullptr;
};

// The screen is the size the window gives it, so a request is refused; the
// editor draws no grip, since there is nothing to drag.
struct ScreenHost : EditorHost
{
    bool resizeEditor(EditorSize) override { return false; }
    bool drawsResizeHandle() const override { return true; }
};

// The editor's page: its own view with the bar in its tree, or an OwnBarPage
// holding it. A shell keeps it ahead of the editor, so the editor's view, which
// holds the frame, goes first.
struct EditorPage
{
    explicit EditorPage(Editor& editorToUse);

    eacp::Graphics::View& view();
    Bar& bar();

private:
    std::optional<Framed> framed;
    std::optional<OwnBarPage> ownBar;
    Editor& editor;
};

// The settings panel as a page, only while shown, under a bar whose Done calls
// onDone. The page owns the panel it opened until it is closed.
class SettingsPage
{
public:
    SettingsPanel& open(OwningPointer<SettingsPanel> panelToShow,
                        Placement placement,
                        std::function<void()> onDone);
    void close();

    SettingsPanel* panel() const noexcept { return shown.get(); }

private:
    std::optional<Framed> framed;
    OwningPointer<SettingsPanel> shown;
};

} // namespace MakeASound::Standalone
