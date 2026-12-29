#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <eacp/UI/UI.h>

namespace MakeASoundExamples
{
using namespace MakeASound;

// A parameter's name, slider and value text. A drag is one host gesture.
class ParameterSlider final : public eacp::UI::Component
{
public:
    ParameterSlider(Plugin& pluginToUse, Parameter& parameterToUse);

    void refresh();
    void resized() override;

private:
    Plugin& plugin;
    Parameter& parameter;

    eacp::UI::Label name;
    eacp::UI::Slider slider;
    eacp::UI::Label value;
};

} // namespace MakeASoundExamples
