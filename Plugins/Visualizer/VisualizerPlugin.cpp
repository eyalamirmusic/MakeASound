#include "VisualizerPlugin.h"

#include "SceneRegistry.h"
#include "VisualizerEditor.h"

namespace MakeASoundExamples
{

VisualizerParams::VisualizerParams()
    : visualizer("Visualizer",
                 Visualizer::getSceneNames(),
                 0,
                 {.id = "visualizer", .versionHint = 1})
{
    add(visualizer, sensitivity);
}

bool VisualizerPlugin::acceptsLayout(const BusLayout& proposed) const
{
    auto width = proposed.getMainInputChannels();

    return proposed.inputs.size() == 1 && proposed.outputs.size() == 1
           && proposed.getMainOutputChannels() == width && width >= 1 && width <= 2
           && proposed.midiInputs.empty() && proposed.midiOutputs.empty();
}

void VisualizerPlugin::prepare(const ProcessSpec& spec)
{
    audioTap.setSampleRate(spec.sampleRate);
}

void VisualizerPlugin::process(ProcessContext& context) noexcept
{
    audioTap.push(context.mainOutput());
}

OwningPointer<Editor> VisualizerPlugin::createEditor()
{
    return EA::makeOwned<VisualizerEditor>(*this);
}

} // namespace MakeASoundExamples
