#include "ConvolutionReverbPlugin.h"

#include "BuiltInIRs.h"
#include "ConvolutionReverbEditor.h"

#include <algorithm>
#include <utility>

namespace MakeASoundExamples
{
namespace
{
constexpr auto selectionKey = "impulseResponse";
constexpr auto smoothingSeconds = 0.02f;
} // namespace

void ConvolutionReverbState::reflect(Miro::Reflector& ref)
{
    State::reflect(ref);

    if (ref.isSaving())
    {
        ref[selectionKey](selection);
    }
    else if (holdsObjectAt(ref, selectionKey))
    {
        selection = {"", ""};
        ref[selectionKey](selection);
    }
}

ConvolutionReverbPlugin::ConvolutionReverbPlugin()
{
    followSelection();
}

bool ConvolutionReverbPlugin::acceptsLayout(const BusLayout& proposed) const
{
    auto inputs = proposed.getMainInputChannels();
    auto outputs = proposed.getMainOutputChannels();

    return proposed.inputs.size() == 1 && proposed.outputs.size() == 1 && inputs >= 1
           && inputs <= outputs && outputs <= 2 && proposed.midiInputs.empty()
           && proposed.midiOutputs.empty();
}

void ConvolutionReverbPlugin::prepare(const ProcessSpec& spec)
{
    auto numInputs = spec.layout.getMainInputChannels();

    dryStorage.setSize(numInputs, spec.maxBlockSize);
    player.prepare(spec.sampleRate,
                   spec.maxBlockSize,
                   numInputs,
                   spec.layout.getMainOutputChannels());

    for (auto* smoother: {&mix, &gain})
    {
        smoother->setSampleRate(spec.sampleRate);
        smoother->setRampTime(smoothingSeconds);
    }

    auto fadeSamples = std::max(1.0, playerOptions.fadeSeconds * spec.sampleRate);
    responseLevelStep = static_cast<float>(1.0 / fadeSamples);
    reset();
}

void ConvolutionReverbPlugin::reset() noexcept
{
    player.reset();
    updateSmootherTargets();
    mix.reset(mix.getTarget());
    gain.reset(gain.getTarget());
    responseLevel = hasResponse ? 1.f : 0.f;
}

void ConvolutionReverbPlugin::process(ProcessContext& context) noexcept
{
    auto& output = context.mainOutput();
    auto numSamples = output.getNumSamples();
    auto dry = dryStorage.getSubBuffer(0, numSamples);

    if (dry.isEmpty() || dry.getNumSamples() < numSamples)
    {
        output.clear();
        return;
    }

    dry.copyFrom(context.mainInput());

    // Before process(), so that the response it finds has already arrived there.
    updateSmootherTargets();
    player.process(dry, output);

    if (areLevelsSettled())
        mixAtSettledLevels(dry, output);
    else
        mixAtRampingLevels(dry, output);
}

int ConvolutionReverbPlugin::tailSamples() const noexcept
{
    return player.getTailLengthInSamples();
}

OwningPointer<Editor> ConvolutionReverbPlugin::createEditor()
{
    return EA::makeOwned<ConvolutionReverbEditor>(*this);
}

void ConvolutionReverbPlugin::selectBuiltIn(std::string_view id)
{
    state.selection = {std::string {id}, ""};
    state.markChanged();
}

bool ConvolutionReverbPlugin::selectFile(const FilePath& path)
{
    if (!player.load(path))
    {
        loadError = "Could not load " + path.fileName() + "; nothing changed";
        return false;
    }

    state.selection = {"", path.str()};
    loadedSelection = state.selection;
    state.markChanged();
    return true;
}

const ConvolutionReverb::IRSelection&
    ConvolutionReverbPlugin::getSelection() const noexcept
{
    return state.selection;
}

std::string ConvolutionReverbPlugin::getSelectionName() const
{
    if (state.selection.isFile())
        return FilePath {state.selection.file}.fileName();

    auto index = ConvolutionReverb::findBuiltInIR(state.selection.builtIn);

    if (index < 0)
        return state.selection.builtIn;

    return std::string {ConvolutionReverb::getBuiltInIRs()[index].name};
}

void ConvolutionReverbPlugin::followSelection()
{
    loadError.clear();

    if (loadedSelection == state.selection)
        return;

    if (loadSelection())
    {
        loadedSelection = state.selection;
        return;
    }

    loadedSelection.reset();
    player.clear();
    loadError = "Could not load " + getSelectionName() + "; playing dry";
}

bool ConvolutionReverbPlugin::loadSelection()
{
    if (state.selection.isFile())
        return player.load(FilePath {state.selection.file});

    auto index = ConvolutionReverb::findBuiltInIR(state.selection.builtIn);
    return index >= 0
           && player.load(ConvolutionReverb::getBuiltInIRs()[index].getFlac());
}

void ConvolutionReverbPlugin::announceTailIfChanged() noexcept
{
    auto seconds = player.getTailLengthInSeconds();

    if (std::exchange(announcedTailSeconds, seconds) != seconds)
        notifyHostTailChanged();
}

void ConvolutionReverbPlugin::updateSmootherTargets() noexcept
{
    auto bypassed = params.bypass.isOn();
    hasResponse = player.getTailLengthInSamples() > 0;
    mix.setTarget(bypassed ? 0.f : params.mix.get());
    gain.setTarget(bypassed ? 1.f : params.outputGain.gain());
}

bool ConvolutionReverbPlugin::areLevelsSettled() const noexcept
{
    auto finalResponseLevel = hasResponse ? 1.f : 0.f;

    return !mix.isSmoothing() && !gain.isSmoothing()
           && responseLevel == finalResponseLevel;
}

void ConvolutionReverbPlugin::mixAtSettledLevels(Buffer& dry,
                                                 Buffer& output) noexcept
{
    auto wetLevel = mix.getCurrent();
    auto dryLevel = 1.f - wetLevel * responseLevel;

    output.applyGain(wetLevel);

    for (auto channel = 0; channel < output.getNumChannels(); ++channel)
    {
        auto dryChannel = std::min(channel, dry.getNumChannels() - 1);
        output.getSingleChannel(channel).addFrom(dry.getSingleChannel(dryChannel),
                                                 dryLevel);
    }

    output.applyGain(gain.getCurrent());
}

void ConvolutionReverbPlugin::mixAtRampingLevels(const Buffer& dry,
                                                 Buffer& output) noexcept
{
    for (auto n = 0; n < output.getNumSamples(); ++n)
    {
        auto wetLevel = mix.next();
        auto dryLevel = 1.f - wetLevel * getNextResponseLevel();
        auto level = gain.next();

        for (auto channel = 0; channel < output.getNumChannels(); ++channel)
        {
            auto dryChannel = std::min(channel, dry.getNumChannels() - 1);
            auto mixed =
                dry[dryChannel][n] * dryLevel + output[channel][n] * wetLevel;
            output[channel][n] = mixed * level;
        }
    }
}

float ConvolutionReverbPlugin::getNextResponseLevel() noexcept
{
    auto step = hasResponse ? responseLevelStep : -responseLevelStep;
    responseLevel = std::clamp(responseLevel + step, 0.f, 1.f);
    return responseLevel;
}

} // namespace MakeASoundExamples
