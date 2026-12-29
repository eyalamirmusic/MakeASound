#pragma once

#include "AudioTap.h"

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace MakeASoundExamples
{
using namespace MakeASound;

struct VisualizerParams : ParameterGroup
{
    VisualizerParams();

    ChoiceParam visualizer;
    DecibelParam sensitivity {
        "Sensitivity", -24.f, 24.f, 0.f, {.id = "sensitivity", .versionHint = 1}};
};

struct VisualizerPlugin : StatePlugin<State<VisualizerParams>>
{
    std::string_view name() const override { return "Visualizer"; }

    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }
    bool acceptsLayout(const BusLayout& proposed) const override;

    void prepare(const ProcessSpec& spec) override;
    void process(ProcessContext& context) noexcept override;

    OwningPointer<Editor> createEditor() override;

    Visualizer::AudioTap audioTap;
};

} // namespace MakeASoundExamples
