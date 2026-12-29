// HostFixtureEffect: a stereo effect with a mono sidechain that starts off, for
// the hosting suites to load. It also takes mono main buses and a stereo or no
// sidechain (acceptsLayout). It passes its main input through and has
//
//   Cutoff         a skewed range with a unit, for text through the controller
//   Latency        its own latency in samples, so a host sees it change
//   Alt Names      renames Cutoff to Frequency when a state is loaded with it on
//   Peak           written by the plugin: the main input's peak
//   Sidechain      written by the plugin: the sidechain's peak
//   Seen Tempo     written by the plugin: the playhead's tempo
//   Seen Playing   written by the plugin: whether the playhead is playing
//   Rate Fraction  written by the plugin: the fractional part of the rate it was
//                  prepared at, so a host sees whether its rate arrived unrounded
//   Seen Offline   written by the plugin: the block's ProcessContext::isOffline
//   Seen Transport written by the plugin: which playhead fields arrived, a mask
//                  (transportBits below)
//   Seen Position  written by the plugin: the playhead's quarter-note position
//
// and a fixed, finite tail of 4800 samples for a host to read.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <algorithm>
#include <cmath>

namespace
{
using namespace MakeASound;

struct RenamableParam : FloatParam
{
    using FloatParam::FloatParam;
    using FloatParam::setDisplayInfo;
};

struct EffectParams : ParameterGroup
{
    EffectParams()
    {
        add(cutoff,
            latency,
            altNames,
            peak,
            sidechain,
            seenTempo,
            seenPlaying,
            rateFraction,
            seenOffline,
            seenTransport,
            seenPosition);
    }

    // Every one from the first release, as an AU build asks.
    static constexpr auto first = ParameterOptions {.versionHint = 1};

    RenamableParam cutoff {"Cutoff",
                           FloatRange::withCentre(20.f, 20000.f, 1000.f),
                           1000.f,
                           {.label = "Hz", .versionHint = 1}};
    IntParam latency {"Latency", 0, 1024, 0, first};
    BoolParam altNames {"Alt Names", false, first};
    FloatParam peak {"Peak", 0.f, 1.f, 0.f, first};
    FloatParam sidechain {"Sidechain", 0.f, 1.f, 0.f, first};
    FloatParam seenTempo {"Seen Tempo", 0.f, 1000.f, 0.f, first};
    BoolParam seenPlaying {"Seen Playing", false, first};
    FloatParam rateFraction {"Rate Fraction", 0.f, 1.f, 0.f, first};
    BoolParam seenOffline {"Seen Offline", false, first};
    IntParam seenTransport {"Seen Transport", 0, 63, 0, first};
    FloatParam seenPosition {"Seen Position", 0.f, 1000.f, 0.f, first};
};

// Seen Transport's bits, one per Playhead flag; the hosting suites spell
// them out the same.
int transportBits(const Playhead& playhead) noexcept
{
    return (playhead.hasTempo ? 1 : 0) | (playhead.hasTimeSignature ? 2 : 0)
           | (playhead.hasPpqPosition ? 4 : 0) | (playhead.hasBarStart ? 8 : 0)
           | (playhead.hasLoopPoints ? 16 : 0) | (playhead.isLooping ? 32 : 0);
}

float peakOf(const Buffer& buffer) noexcept
{
    auto peak = 0.f;

    for (auto ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (auto sample: buffer[ch])
            peak = std::max(peak, std::abs(sample));

    return peak;
}

struct EffectPlugin : StatePlugin<State<EffectParams>>
{
    std::string_view name() const override { return "HostFixtureEffect"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::stereoInOut();
        layout.inputs.add({.name = "Sidechain",
                           .numChannels = 1,
                           .isMain = false,
                           .activeByDefault = false});
        return layout;
    }

    // More than one layout, for a host to list and switch between: main buses
    // of one or two channels, the input's the output's, and a sidechain of one
    // or two, or off.
    bool acceptsLayout(const BusLayout& proposed) const override
    {
        auto width = proposed.getMainInputChannels();

        return proposed.inputs.size() == 2 && proposed.outputs.size() == 1
               && (width == 1 || width == 2)
               && proposed.getMainOutputChannels() == width
               && proposed.inputs[1].numChannels >= 0
               && proposed.inputs[1].numChannels <= 2 && proposed.midiInputs.empty()
               && proposed.midiOutputs.empty();
    }

    int latencySamples() const noexcept override { return params.latency.get(); }

    // 0.1 s at 48 kHz, so an AU host reads it back whole.
    int tailSamples() const noexcept override { return 4800; }

    // A wrapper loads the parameters and the rest apart, the rest on the message
    // thread, where a rename belongs.
    void loadState(std::string_view data, StateContext context) override
    {
        StatePlugin::loadState(data, context);
        applyNames();
    }

    void loadStateExceptParameters(std::string_view data,
                                   StateContext context) override
    {
        StatePlugin::loadStateExceptParameters(data, context);
        applyNames();
    }

    void applyNames()
    {
        auto alt = params.altNames.isOn();
        params.cutoff.setDisplayInfo(alt ? "Frequency" : "Cutoff", {}, "Hz");
        refreshParameterNames();
    }

    void prepare(const ProcessSpec& spec) override
    {
        rateFraction =
            static_cast<float>(spec.sampleRate - std::floor(spec.sampleRate));
    }

    void process(ProcessContext& context) noexcept override
    {
        const auto& input = context.mainInput();
        auto& output = context.mainOutput();

        if (!input.isEmpty()
            && input.getChannelPointers() != output.getChannelPointers())
            output.copyFrom(input);

        params.peak.setValue(peakOf(input));
        params.sidechain.setValue(
            context.inputs.size() > 1 ? peakOf(context.inputs[1]) : 0.f);
        params.seenTempo.setValue(static_cast<float>(context.playhead.bpm));
        params.seenPlaying.setValue(context.playhead.isPlaying ? 1.f : 0.f);
        params.rateFraction.setValue(rateFraction);
        params.seenOffline.setValue(context.isOffline ? 1.f : 0.f);
        params.seenTransport.setValue(
            static_cast<float>(transportBits(context.playhead)));
        params.seenPosition.setValue(
            static_cast<float>(context.playhead.ppqPosition));
    }

    float rateFraction = 0.f;
};
} // namespace

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound Tests";
    module.manufacturerCode = "MkTs";
    module.plugins.add({.name = "HostFixtureEffect",
                        .category = Category::Effect,
                        .pluginCode = "HfEf",
                        .create = [] { return EA::makeOwned<EffectPlugin>(); }});
    return module;
}

} // namespace MakeASound
