// HostFixtureBrokenState: a stereo effect with one bug on purpose, for the
// validator's self-tests: a key mix-up, its load reading Low Cut from where the
// state keeps High Cut and the other way round, so every save and restore
// swaps the two. "Plugin state restoration" must fail on it from strictness 8,
// where the state saved after a restore must match the one restored. Below 8
// it passes, as under pluginval: there a parameter's value is read after one
// restore and compared with the value after another of the same state, which
// any load that depends on nothing but the state passes.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace
{
using namespace MakeASound;

struct BrokenStateParams : ParameterGroup
{
    BrokenStateParams() { add(lowCut, highCut); }

    FloatParam lowCut {"Low Cut", 0.f, 1.f, 0.2f};
    FloatParam highCut {"High Cut", 0.f, 1.f, 0.8f};
};

struct BrokenStatePlugin : StatePlugin<State<BrokenStateParams>>
{
    std::string_view name() const override { return "HostFixtureBrokenState"; }

    // The bug: the two values land crossed.
    void loadParameters(std::string_view data, StateContext context) override
    {
        StatePlugin::loadParameters(data, context);

        const auto low = params.lowCut.get();
        params.lowCut.setValue(params.highCut.get());
        params.highCut.setValue(low);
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
        {.name = "HostFixtureBrokenState",
         .category = Category::Effect,
         .pluginCode = "HfBs",
         .create = [] { return EA::makeOwned<BrokenStatePlugin>(); }});
    return module;
}

} // namespace MakeASound
