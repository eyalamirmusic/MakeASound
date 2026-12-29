#include "ParameterSlider.h"

namespace MakeASoundExamples
{

ParameterSlider::ParameterSlider(Plugin& pluginToUse, Parameter& parameterToUse)
    : plugin(pluginToUse)
    , parameter(parameterToUse)
    , name(std::string {parameterToUse.name()})
{
    value.setJustification(eacp::UI::Justification::Right);
    value.setThemeColour(eacp::UI::ThemeKeys::dimText);
    slider.setDefaultValue(parameter.toNormalized(parameter.defaultValue()));

    slider.onDragStart = [this]
    {
        if (auto* host = plugin.hostEditListener())
            host->beginParameterEdit(parameter.index());
    };

    slider.onValueChange = [this](float normalized)
    {
        parameter.setNormalized(normalized);
        refresh();

        if (auto* host = plugin.hostEditListener())
            host->performParameterEdit(parameter.index(), parameter.getNormalized());
    };

    slider.onDragEnd = [this]
    {
        if (auto* host = plugin.hostEditListener())
            host->endParameterEdit(parameter.index());
    };

    addChildren({name, slider, value});
    refresh();
}

void ParameterSlider::refresh()
{
    slider.setValue(parameter.getNormalized());

    auto text = parameter.valueToText(parameter.getValue());

    if (text != value.getText())
        value.setText(std::move(text));
}

void ParameterSlider::resized()
{
    auto area = getLocalBounds();
    name.setBounds(area.removeFromLeft(70.f));
    value.setBounds(area.removeFromRight(80.f));
    area.removeFromRight(8.f);
    slider.setBounds(area);
}

} // namespace MakeASoundExamples
