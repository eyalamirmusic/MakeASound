// HostFixtureSingleObject: a single-component VST3 effect written straight
// against the SDK's SingleComponentEffect, not through MakeASound's adapter
// (whose halves share one parameter store, so they cannot drift apart). Its
// processor and its controller keep their own copy of its one parameter, as real
// single-object plugins do:
//
//   Value  defaults to 0.5 in the controller, while the processor starts at 0.2
//          and saves that in its component state
//
// The component's setState updates the processor's copy alone, and the
// controller learns the value only through setComponentState, so a host that
// never hands the controller the component's state shows the default.

// First: it renames IEditController's setState/getState while it includes
// ivsteditcontroller.h, so the IComponent ones below are the component's.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/main/pluginfactory.h"

namespace
{
using namespace Steinberg;
using namespace Steinberg::Vst;

constexpr auto valueId = ParamID(1);
constexpr auto controllerDefault = 0.5;
constexpr auto processorStart = 0.2;

class SingleObject : public SingleComponentEffect
{
public:
    static FUnknown* create(void*)
    {
        return static_cast<IAudioProcessor*>(new SingleObject());
    }

    tresult PLUGIN_API initialize(FUnknown* context) override
    {
        auto result = SingleComponentEffect::initialize(context);

        if (result != kResultOk)
            return result;

        addAudioInput(STR16("Input"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Output"), SpeakerArr::kStereo);

        parameters.addParameter(STR16("Value"),
                                nullptr,
                                0,
                                controllerDefault,
                                ParameterInfo::kCanAutomate,
                                valueId);

        return kResultOk;
    }

    // The component's state: the processor's copy alone.
    tresult PLUGIN_API setState(IBStream* state) override
    {
        auto loaded = 0.0;

        if (!read(state, loaded))
            return kResultFalse;

        processorValue = loaded;
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream* state) override
    {
        auto streamer = IBStreamer(state, kLittleEndian);
        return streamer.writeDouble(processorValue) ? kResultOk : kResultFalse;
    }

    // How the controller learns the processor's value.
    tresult PLUGIN_API setComponentState(IBStream* state) override
    {
        auto loaded = 0.0;

        if (!read(state, loaded))
            return kResultFalse;

        return setParamNormalized(valueId, loaded);
    }

    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }

    tresult PLUGIN_API process(ProcessData& data) override
    {
        if (auto* changes = data.inputParameterChanges)
        {
            for (auto i = 0; i < changes->getParameterCount(); ++i)
            {
                auto* queue = changes->getParameterData(i);
                auto count = queue != nullptr ? queue->getPointCount() : 0;

                if (count > 0 && queue->getParameterId() == valueId)
                {
                    auto offset = int32();
                    auto value = ParamValue();

                    if (queue->getPoint(count - 1, offset, value) == kResultOk)
                        processorValue = value;
                }
            }
        }

        for (auto bus = 0; bus < data.numOutputs; ++bus)
        {
            auto& output = data.outputs[bus];

            for (auto channel = 0; channel < output.numChannels; ++channel)
                if (output.channelBuffers32 != nullptr
                    && output.channelBuffers32[channel] != nullptr)
                    for (auto sample = 0; sample < data.numSamples; ++sample)
                        output.channelBuffers32[channel][sample] = 0.f;

            output.silenceFlags = (uint64(1) << output.numChannels) - 1;
        }

        return kResultOk;
    }

private:
    static bool read(IBStream* state, double& value)
    {
        auto streamer = IBStreamer(state, kLittleEndian);
        return streamer.readDouble(value);
    }

    double processorValue = processorStart;
};
} // namespace

BEGIN_FACTORY("MakeASound", "https://makeasound.invalid", "", PFactoryInfo::kUnicode)

DEF_CLASS2(INLINE_UID(0x5D1A6E3B, 0x7C2F4A90, 0x9E41B3D8, 0x2F6C0A17),
           PClassInfo::kManyInstances,
           kVstAudioEffectClass,
           "HostFixtureSingleObject",
           0,
           "Fx",
           "1.0.0",
           kVstVersionString,
           SingleObject::create)

END_FACTORY
