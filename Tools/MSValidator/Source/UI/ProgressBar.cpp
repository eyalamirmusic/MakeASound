#include "ProgressBar.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace MakeASound::MSValidator::UI
{

namespace Widgets = eacp::UI;

ProgressBar::ProgressBar(std::string textToUse)
    : text(std::move(textToUse))
{
    setInterceptsMouseClicks(false);
}

void ProgressBar::setValue(double newValue)
{
    const auto clamped = std::isnan(newValue) ? 0.0 : std::clamp(newValue, 0.0, 1.0);

    if (clamped == value)
        return;

    value = clamped;
    repaint();
}

double ProgressBar::getValue() const
{
    return value;
}

void ProgressBar::setText(std::string newText)
{
    if (newText == text)
        return;

    text = std::move(newText);
    repaint();
}

const std::string& ProgressBar::getText() const
{
    return text;
}

void ProgressBar::setAccentColour(const Widgets::Color& colour)
{
    accent = colour;
    repaint();
}

void ProgressBar::paint(Widgets::Graphics& g)
{
    const auto& theme = getHostTheme();
    const auto area = getLocalBounds();
    const auto corner = theme.get(ThemeKeys::progressBarCorner,
                                  theme.get(Widgets::ThemeKeys::sliderCorner));

    g.setColour(theme.get(ThemeKeys::progressBarTrack,
                          theme.get(Widgets::ThemeKeys::panel)));
    g.fillRoundedRect(area, corner);

    if (value > 0.0)
    {
        const auto fill = accent.value_or(theme.get(
            ThemeKeys::progressBarFill, theme.get(Widgets::ThemeKeys::accent)));

        g.setColour(fill);
        g.fillRoundedRect(area.withWidth(area.w * static_cast<float>(value)),
                          corner);
    }

    g.setColour(theme.get(Widgets::ThemeKeys::outline));
    g.drawRoundedRect(area, corner);

    if (!text.empty())
    {
        g.setColour(theme.get(ThemeKeys::progressBarText,
                              theme.get(Widgets::ThemeKeys::text)));
        g.drawText(text, area, Widgets::Justification::Centred);
    }
}

} // namespace MakeASound::MSValidator::UI
