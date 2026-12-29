#include "ScreenPages.h"

#include <eacp/Core/Utils/Logging.h>

#include <algorithm>
#include <cmath>

namespace MakeASound::Standalone
{
namespace Graphics = eacp::Graphics;
namespace Widgets = eacp::UI;

namespace
{
constexpr auto barPadding = 8.f;
constexpr auto buttonWidth = 110.f;
constexpr auto toggleWidth = 210.f;
constexpr auto settingsTitle = "Audio / MIDI Settings";

// The largest size the editor allows inside the area: a fixed editor its own,
// a resizable one the area fitted to its ratio and bounds. The minimum wins
// when the area is smaller, and the screen then clips the editor.
EditorSize fitEditor(const Editor& editor, const Graphics::Rect& area)
{
    auto rule = editor.constraints();

    if (!rule.resizable)
        return rule.constrain(editor.initialSize());

    auto width = static_cast<double>(area.w);
    auto height = static_cast<double>(area.h);

    if (rule.aspectRatio.width > 0 && rule.aspectRatio.height > 0)
    {
        auto scale = std::min(width / rule.aspectRatio.width,
                              height / rule.aspectRatio.height);
        width = rule.aspectRatio.width * scale;
        height = rule.aspectRatio.height * scale;
    }

    return rule.constrain(
        {static_cast<int>(std::floor(width)), static_cast<int>(std::floor(height))});
}
} // namespace

Graphics::Rect centreEditor(const Editor& editor, const Graphics::Rect& area)
{
    auto size = fitEditor(editor, area);
    auto width = static_cast<float>(size.width);
    auto height = static_cast<float>(size.height);

    return {area.x + std::max(0.f, (area.w - width) * 0.5f),
            area.y + std::max(0.f, (area.h - height) * 0.5f),
            width,
            height};
}

Bar::Bar()
{
    title.setFontSize(17.f);

    checkbox.setVisible(false);

    addAndMakeVisible(title);
    addChildComponent(checkbox);
    addAndMakeVisible(button);
}

void Bar::label(const std::string& text,
                const std::string& buttonText,
                std::function<void()> onClick)
{
    title.setText(text);
    button.setText(buttonText);
    button.onClick = std::move(onClick);
}

void Bar::toggle(const std::string& text,
                 bool checked,
                 std::function<void(bool)> onChange)
{
    checkbox.setText(text);
    checkbox.setChecked(checked);
    checkbox.onChange = std::move(onChange);
    checkbox.setVisible(true);
    resized();
}

void Bar::paint(Widgets::Graphics& g)
{
    g.fillAll(getHostTheme().get(Widgets::ThemeKeys::panel));
}

void Bar::resized()
{
    auto area = getLocalBounds().inset(barPadding);
    button.setBounds(area.removeFromRight(buttonWidth));
    area.removeFromRight(barPadding);

    if (checkbox.isVisible())
    {
        checkbox.setBounds(area.removeFromRight(toggleWidth));
        area.removeFromRight(barPadding);
    }

    title.setBounds(area);
}

Framed::Framed(Widgets::Component& contentToUse, Placement placementToUse)
    : content(contentToUse)
    , placement(std::move(placementToUse))
{
    addAndMakeVisible(bar);
    addAndMakeVisible(content);
}

void Framed::paint(Widgets::Graphics& g)
{
    g.fillAll(getHostTheme().get(Widgets::ThemeKeys::background));
}

void Framed::resized()
{
    auto area = getLocalBounds();
    bar.setBounds(area.removeFromTop(barHeight));
    content.setBounds(placement(area));
}

bool frame(std::optional<Framed>& framed, Graphics::View& view, Placement placement)
{
    auto* host = dynamic_cast<Widgets::ComponentHost*>(&view);
    auto* root = host != nullptr ? host->getRootComponent() : nullptr;

    if (root == nullptr)
        return false;

    framed.emplace(*root, std::move(placement));
    host->setRootComponent(*framed);
    return true;
}

OwnBarPage::OwnBarPage(Graphics::View& editorToUse, Placement placementToUse)
    : editor(editorToUse)
    , placement(std::move(placementToUse))
{
    barHost.setFontPointSize(17.f);
    barHost.setRootComponent(bar);

    addSubview(barHost);
    addSubview(editor);
}

void OwnBarPage::paint(Graphics::Context& context)
{
    context.setColor(Widgets::defaultTheme().get(Widgets::ThemeKeys::background));
    context.fillRect(getLocalBounds());
}

void OwnBarPage::resized()
{
    auto area = getLocalBounds().inset(getSafeAreaInsets());
    barHost.setBounds(area.removeFromTop(barHeight));
    editor.setBounds(placement(area));
}

void OwnBarPage::safeAreaInsetsChanged()
{
    resized();
}

void Screen::show(Graphics::View& page)
{
    if (shown != nullptr)
        removeSubview(*shown);

    shown = &page;
    addSubview(page);
    page.setBounds(getLocalBounds());
}

void Screen::resized()
{
    if (shown != nullptr)
        shown->setBounds(getLocalBounds());
}

EditorPage::EditorPage(Editor& editorToUse)
    : editor(editorToUse)
{
    auto centred = [this](const Graphics::Rect& area)
    { return centreEditor(editor, area); };

    if (!frame(framed, editor.view(), centred))
    {
        ownBar.emplace(editor.view(), centred);
        eacp::LOG("Standalone: the editor is no ComponentHost; the bar has its own");
    }
}

Graphics::View& EditorPage::view()
{
    if (ownBar)
        return *ownBar;

    return editor.view();
}

Bar& EditorPage::bar()
{
    return ownBar ? ownBar->bar : framed->bar;
}

SettingsPanel& SettingsPage::open(OwningPointer<SettingsPanel> panelToShow,
                                  Placement placement,
                                  std::function<void()> onDone)
{
    close();

    shown = std::move(panelToShow);
    frame(framed, *shown, std::move(placement));
    framed->bar.label(settingsTitle, "Done", std::move(onDone));

    return *shown;
}

void SettingsPage::close()
{
    shown.reset();
    framed.reset();
}

} // namespace MakeASound::Standalone
