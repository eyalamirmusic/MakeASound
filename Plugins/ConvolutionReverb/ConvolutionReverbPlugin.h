#pragma once

#include "IRSelection.h"

#include <MakeASound/Convolution/MakeASoundConvolution.h>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <optional>

namespace MakeASoundExamples
{
using namespace MakeASound;

struct ConvolutionReverbParams : ParameterGroup
{
    ConvolutionReverbParams() { add(mix, outputGain, bypass); }

    PercentParam mix {"Mix", 0.35f, {.id = "mix", .versionHint = 1}};
    DecibelParam outputGain {
        "Output", -36.f, 12.f, 0.f, {.id = "output", .versionHint = 1}};
    BoolParam bypass {
        "Bypass", false, {.id = "bypass", .bypass = true, .versionHint = 1}};
};

struct ConvolutionReverbState : State<ConvolutionReverbParams>
{
    void reflect(Miro::Reflector& ref) override;

    ConvolutionReverb::IRSelection selection;
};

// The impulse response follows the state's selection. All but process(), reset()
// and tailSamples() on the message thread.
class ConvolutionReverbPlugin final : public StatePlugin<ConvolutionReverbState>
{
public:
    ConvolutionReverbPlugin();

    std::string_view name() const override { return "Convolution Reverb"; }

    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }
    bool acceptsLayout(const BusLayout& proposed) const override;

    void prepare(const ProcessSpec& spec) override;
    void process(ProcessContext& context) noexcept override;
    void reset() noexcept override;

    int tailSamples() const noexcept override;

    OwningPointer<Editor> createEditor() override;

    void selectBuiltIn(std::string_view id);

    // False for a file without usable audio, which changes nothing but the error.
    bool selectFile(const FilePath& path);

    const ConvolutionReverb::IRSelection& getSelection() const noexcept;
    std::string getSelectionName() const;

    // The last load's, empty when it worked.
    const std::string& getLoadError() const noexcept { return loadError; }

    const Convolution::IRPlayer& getPlayer() const noexcept { return player; }

private:
    void followSelection();
    bool loadSelection();
    void announceTailIfChanged() noexcept;
    void updateSmootherTargets() noexcept;
    bool areLevelsSettled() const noexcept;
    void mixAtSettledLevels(Buffer& dry, Buffer& output) noexcept;
    void mixAtRampingLevels(const Buffer& dry, Buffer& output) noexcept;
    float getNextResponseLevel() noexcept;

    double announcedTailSeconds = 0.0;

    const Convolution::IRPlayerOptions playerOptions {.onResponseChanged = [this]
                                                      { announceTailIfChanged(); }};
    Convolution::IRPlayer player {playerOptions};

    std::optional<ConvolutionReverb::IRSelection> loadedSelection;
    std::string loadError;

    Buffer dryStorage;
    Smoother mix;
    Smoother gain;

    // Follows the player's own fade from and to silence, for the dry signal to fill.
    bool hasResponse = false;
    float responseLevel = 0.f;
    float responseLevelStep = 1.f;

    EA::Listener selectionFollower {state.stateChanged(),
                                    [this] { followSelection(); },
                                    EA::Listener::Modes::TriggerOnEvent};
};

} // namespace MakeASoundExamples
