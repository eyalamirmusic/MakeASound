#pragma once

#include <eacp/UI/Widgets/Widgets.h>

#include <optional>
#include <string>

// A determinate progress bar, written as an eacp stock widget is (Widgets.h):
// drawn in its host's theme under keys of its own, which fall back to the
// shared roles, with an accent colour of its own winning over both. Kept free of
// MSValidator so it can move to eacp's UI/Widgets as it is (plan.md, "UI"),
// its keys into eacp's ThemeKeys.h under the same names.
namespace MakeASound::MSValidator::UI
{

namespace ThemeKeys
{
// The empty track, the filled part and the caption over them. Unset, they are
// the panel, the accent and the text.
inline constexpr eacp::UI::ColourKey progressBarTrack {"progressBar.track"};
inline constexpr eacp::UI::ColourKey progressBarFill {"progressBar.fill"};
inline constexpr eacp::UI::ColourKey progressBarText {"progressBar.text"};
inline constexpr eacp::UI::NumberKey progressBarCorner {"progressBar.cornerRadius"};
} // namespace ThemeKeys

class ProgressBar final : public eacp::UI::Component
{
public:
    explicit ProgressBar(std::string textToUse = {});

    // 0 to 1, clamped; a NaN reads as 0, so a ratio over a count of zero can be
    // passed as it is.
    void setValue(double newValue);
    double getValue() const;

    // Drawn centred over the bar ("12 of 40 tests"); empty draws none.
    void setText(std::string newText);
    const std::string& getText() const;

    void setAccentColour(const eacp::UI::Color& colour);

    void paint(eacp::UI::Graphics& g) override;

private:
    double value = 0.0;
    std::string text;
    std::optional<eacp::UI::Color> accent;
};

} // namespace MakeASound::MSValidator::UI
