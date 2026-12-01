// HostFixtureAutomation: a stereo effect that plays its automation back as
// audio, for the hosting suites' sample-accurate automation cases. Every sample
// of its left channel is parameter A's normalized value at that sample, and of
// its right channel B's: the block's paramChanges as the format adapter and the
// wrapper delivered them, the value before the first change and at the block's
// end included. Its input is ignored. Both run 0 to 1, so a host's plain value,
// the normalized one and what comes out are the same number.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <array>

namespace
{
using namespace MakeASound;

struct AutomationParams : ParameterGroup
{
    AutomationParams() { add(a, b); }

    static constexpr auto first = ParameterOptions {.versionHint = 1};

    FloatParam a {"A", 0.f, 1.f, 0.f, first};
    FloatParam b {"B", 0.f, 1.f, 0.f, first};
};

struct AutomationPlugin : StatePlugin<State<AutomationParams>>
{
    std::string_view name() const override { return "HostFixtureAutomation"; }

    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        auto& output = context.mainOutput();
        const auto& changes = context.paramChanges;

        // The wrapper has set each parameter to its value at the block's end;
        // before its first change, valueAt() gives the change's previous value.
        const auto values = std::array {params.a.getNormalized(),
                                        params.b.getNormalized()};

        for (auto channel = 0; channel < output.getNumChannels(); ++channel)
        {
            auto* samples = output.getChannelPointer(channel);
            auto index = channel < 2 ? channel : 1;

            for (auto i = 0; i < output.getNumSamples(); ++i)
                samples[i] = changes.valueAt(
                    index, i, values[static_cast<size_t>(index)]);
        }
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
        {.name = "HostFixtureAutomation",
         .category = Category::Effect,
         .pluginCode = "HfAt",
         .create = [] { return EA::makeOwned<AutomationPlugin>(); }});
    return module;
}

} // namespace MakeASound
