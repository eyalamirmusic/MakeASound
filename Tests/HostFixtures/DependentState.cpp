// HostFixtureDependentState: a stereo effect whose state is correct but not a
// plain copy of its values, for the validator's self-tests. Its parameters are
// the kinds that Pro-Q 3, Pro-C 2 and Serum 2 have, which pluginval passes and a
// stricter state test would not:
//
//   Gain         an ordinary parameter, saved and restored
//   Linked Gain  follows Gain on every load, whatever the state held (a value
//                another parameter decides)
//   MIDI CC      never persisted: every load puts it back to its default
//   Macro        never persisted: a load leaves it at whatever it was (a
//                MIDI-learn or controller-proxy parameter outside the state)
//
// "Plugin state restoration" must pass on it at every strictness, as pluginval
// does: Macro only because pluginval sets each parameter to the value its
// "Plugin state" test left there (see CoreTests.cpp).

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace
{
using namespace MakeASound;

struct DependentParams : ParameterGroup
{
    DependentParams() { add(gain, linked, midiCC, macro); }

    FloatParam gain {"Gain", 0.f, 1.f, 0.5f};
    FloatParam linked {"Linked Gain", 0.f, 1.f, 0.5f};
    FloatParam midiCC {"MIDI CC", 0.f, 1.f, 0.f};
    FloatParam macro {"Macro", 0.f, 1.f, 0.f};
};

struct DependentStatePlugin : StatePlugin<State<DependentParams>>
{
    std::string_view name() const override { return "HostFixtureDependentState"; }

    void loadParameters(std::string_view data, StateContext context) override
    {
        const auto macro = params.macro.get();

        StatePlugin::loadParameters(data, context);

        params.linked.setValue(params.gain.get());
        params.midiCC.resetToDefault();
        params.macro.setValue(macro);
    }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        const auto& input = context.mainInput();
        auto& output = context.mainOutput();

        if (!input.isEmpty()
            && input.getChannelPointers() != output.getChannelPointers())
            output.copyFrom(input);
    }
};
} // namespace

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound Tests";
    module.manufacturerCode = "MkTs";
    module.plugins.add(
        {.name = "HostFixtureDependentState",
         .category = Category::Effect,
         .pluginCode = "HfDs",
         .create = [] { return EA::makeOwned<DependentStatePlugin>(); }});
    return module;
}

} // namespace MakeASound
