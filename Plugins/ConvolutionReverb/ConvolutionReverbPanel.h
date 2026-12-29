#pragma once

#include "ConvolutionReverbPlugin.h"
#include "ParameterSlider.h"

#include <optional>

namespace MakeASoundExamples
{

// All the controls. An audio file dropped on it is loaded.
class ConvolutionReverbPanel final
    : public eacp::UI::Component
    , public eacp::UI::FileDropTarget
{
public:
    explicit ConvolutionReverbPanel(ConvolutionReverbPlugin& pluginToUse);

    // Shows what the plugin holds now.
    void refresh();

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrop(const Vector<std::string>& files) override;
    void filesDropped(const Vector<std::string>& files,
                      eacp::UI::Point position) override;

    const eacp::UI::ComboBox& getResponses() const noexcept { return responses; }
    const std::string& getStatusText() const { return status.getText(); }

    void stepResponse(int step);

private:
    void chooseFile();
    void loadFile(const std::string& path);
    void selectItem(int index);
    void setBypassed(bool shouldBeBypassed);
    void refreshResponses();
    std::string describeStatus() const;

    ConvolutionReverbPlugin& plugin;
    std::optional<ConvolutionReverb::IRSelection> shownSelection;

    eacp::UI::Label title {"Convolution Reverb"};
    eacp::UI::Button previous {"<"};
    eacp::UI::ComboBox responses {"No impulse response"};
    eacp::UI::Button next {">"};
    eacp::UI::Button load {"Load file..."};
    eacp::UI::Label status;
    ParameterSlider mix;
    ParameterSlider outputGain;
    eacp::UI::Checkbox bypass {"Bypass"};
};

} // namespace MakeASoundExamples
