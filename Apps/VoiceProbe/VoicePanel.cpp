#include "VoicePanel.h"

#include <MakeASound/Common/Math.h>

#include <algorithm>
#include <cmath>

namespace VoiceProbe
{
namespace
{
constexpr auto padding = 14.f;
constexpr auto meterFloorDb = -60.f;
constexpr int rates[] = {16000, 24000, 48000};

bool onPhone()
{
    return eacp::Platform::isIOS();
}

float rowHeight()
{
    return onPhone() ? 34.f : 26.f;
}

float toFraction(float db)
{
    return MakeASound::Math::clampUnit((db - meterFloorDb) / -meterFloorDb);
}

std::string formatDb(float db)
{
    if (db <= -119.f)
        return "silent";

    return std::to_string(static_cast<int>(std::lround(db))) + " dB";
}
} // namespace

void LevelMeter::setLevels(float levelDb, float averageDb)
{
    level = levelDb;
    average = averageDb;
    repaint();
}

void LevelMeter::paint(UI::Graphics& g)
{
    const auto& theme = getHostTheme();
    auto area = getLocalBounds();

    g.setColour(theme.get(UI::ThemeKeys::panel));
    g.fillRoundedRect(area, 4.f);

    auto filled = area;
    filled.w *= toFraction(level);

    g.setColour(theme.get(UI::ThemeKeys::accent));
    g.fillRoundedRect(filled, 4.f);

    auto tick = area;
    tick.x += area.w * toFraction(average) - 1.f;
    tick.w = 2.f;

    g.setColour(theme.get(UI::ThemeKeys::text));
    g.fillRect(tick);
}

VoiceRoot::VoiceRoot(VoiceEngine& engineToUse)
    : engine(engineToUse)
{
    title.setFontSize(onPhone() ? 18.f : 15.f);

    hint.setText("Turn the signal up and watch the mic: with voice processing on "
                 "it should fall back towards the room's noise floor.");

    for (auto* label: {&hint,
                       &status,
                       &rateCaption,
                       &levelCaption,
                       &micCaption,
                       &outputCaption,
                       &micReading,
                       &outputReading})
    {
        label->setThemeColour(UI::ThemeKeys::dimText);
        label->setFontSize(onPhone() ? 12.f : 11.f);
    }

    for (auto value: rates)
        rate.addItem(std::to_string(value) + " Hz");

    wireControls();

    addChildren({title, hint, voice, bypass, gainControl, speech});
    addChildren({rateCaption, rate, levelCaption, level});
    addChildren({micCaption, micMeter, micReading});
    addChildren({outputCaption, outputMeter, outputReading, status});
}

void VoiceRoot::wireControls()
{
    const auto& options = engine.getConfig().voiceProcessing;

    voice.setChecked(options.enabled);
    bypass.setChecked(options.bypass);
    gainControl.setChecked(options.automaticGainControl);
    speech.setChecked(engine.speechLike.load());
    level.setValue(engine.signalLevel.load());

    for (auto i = 0; i < static_cast<int>(std::size(rates)); ++i)
        if (rates[i] == engine.getConfig().sampleRate)
            rate.setSelectedIndex(i);

    voice.onChange = [this](bool on) { engine.setVoiceProcessing(on); };
    bypass.onChange = [this](bool on) { engine.setBypass(on); };
    gainControl.onChange = [this](bool on) { engine.setAutomaticGainControl(on); };
    speech.onChange = [this](bool on) { engine.speechLike.store(on); };
    level.onValueChange = [this](float value) { engine.signalLevel.store(value); };

    rate.onChange = [this](int index)
    {
        if (index >= 0 && index < static_cast<int>(std::size(rates)))
            engine.setSampleRate(rates[index]);
    };
}

void VoiceRoot::refresh()
{
    micMeter.setLevels(engine.getMicLevel(), engine.getMicAverage());
    outputMeter.setLevels(engine.getOutputLevel(), engine.getOutputLevel());

    micReading.setText(formatDb(engine.getMicLevel()) + "  (avg "
                       + formatDb(engine.getMicAverage()) + ")");
    outputReading.setText(formatDb(engine.getOutputLevel()));
    status.setText(describe(engine));
}

void VoiceRoot::paint(UI::Graphics& g)
{
    g.fillAll(getHostTheme().get(UI::ThemeKeys::background));
}

void VoiceRoot::resized()
{
    auto area = getLocalBounds().inset(padding);
    auto row = rowHeight();
    auto gap = 8.f;

    title.setBounds(area.removeFromTop(24.f));
    hint.setBounds(area.removeFromTop(row));
    area.removeFromTop(gap);

    auto toggles = area.removeFromTop(row);
    voice.setBounds(toggles.removeFromLeft(toggles.w * 0.5f));
    bypass.setBounds(toggles.removeFromLeft(toggles.w * 0.5f));
    gainControl.setBounds(toggles);
    area.removeFromTop(gap);

    auto signalRow = area.removeFromTop(row);
    speech.setBounds(signalRow.removeFromLeft(signalRow.w * 0.5f));
    rateCaption.setBounds(signalRow.removeFromLeft(40.f));
    rate.setBounds(signalRow);
    area.removeFromTop(gap);

    auto levelRow = area.removeFromTop(row);
    levelCaption.setBounds(levelRow.removeFromLeft(90.f));
    level.setBounds(levelRow);
    area.removeFromTop(gap * 2.f);

    auto layoutMeter = [&](UI::Label& caption, LevelMeter& meter, UI::Label& reading)
    {
        auto meterRow = area.removeFromTop(row);
        caption.setBounds(meterRow.removeFromLeft(60.f));
        reading.setBounds(meterRow.removeFromRight(onPhone() ? 120.f : 150.f));
        meter.setBounds(meterRow.inset(0.f, 4.f));
        area.removeFromTop(gap);
    };

    layoutMeter(micCaption, micMeter, micReading);
    layoutMeter(outputCaption, outputMeter, outputReading);

    status.setBounds(area.removeFromBottom(row));
}

VoicePanel::VoicePanel(VoiceEngine& engine)
    : root(engine)
{
    setFontPointSize(onPhone() ? 14.f : 13.f);
    setRootComponent(root);

    // As in AudioProbe: on iOS the component tier's on-demand repaint does not
    // reach the screen, so the meters would not move.
    if (onPhone())
        setContinuous(true);
}

} // namespace VoiceProbe
