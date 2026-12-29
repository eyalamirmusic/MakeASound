#pragma once

#include "VoiceEngine.h"

#include <eacp/UI/UI.h>

namespace VoiceProbe
{
namespace UI = eacp::UI;

// A horizontal bar from -60 to 0 dBFS, with a tick at the running average.
class LevelMeter final : public UI::Component
{
public:
    void setLevels(float levelDb, float averageDb);
    void paint(UI::Graphics& g) override;

private:
    float level = -120.f;
    float average = -120.f;
};

class VoiceRoot final : public UI::Component
{
public:
    explicit VoiceRoot(VoiceEngine& engineToUse);

    void refresh();

    void paint(UI::Graphics& g) override;
    void resized() override;

private:
    void wireControls();

    VoiceEngine& engine;

    UI::Label title {"MakeASound voice probe"};
    UI::Label hint;

    UI::Checkbox voice {"Voice processing"};
    UI::Checkbox bypass {"Bypass"};
    UI::Checkbox gainControl {"AGC"};
    UI::Checkbox speech {"Speech-like signal"};

    UI::Label rateCaption {"rate"};
    UI::ComboBox rate {"rate"};

    UI::Label levelCaption {"signal level"};
    UI::Slider level;

    UI::Label micCaption {"mic"};
    LevelMeter micMeter;
    UI::Label micReading;

    UI::Label outputCaption {"playing"};
    LevelMeter outputMeter;
    UI::Label outputReading;

    UI::Label status;
};

class VoicePanel final : public UI::ComponentHost
{
public:
    explicit VoicePanel(VoiceEngine& engine);

    void refresh() { root.refresh(); }

private:
    VoiceRoot root;
};

} // namespace VoiceProbe
