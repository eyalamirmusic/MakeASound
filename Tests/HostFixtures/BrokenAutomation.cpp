// HostFixtureBrokenAutomation: a stereo effect with one bug on purpose, for the
// validator's self-tests: its Drive parameter scales the signal by
// sqrt(1 - 2 drive), a law written for the lower half of the range only, so
// above 0.5 every sample it outputs is NaN. At its default (0.25) it is clean,
// so "Audio processing", which never moves a parameter, passes; "Fuzz
// parameters" only notes what comes out, and the thread-safety test expects
// nothing of it. "Automation", which processes under random values and checks
// the output, must fail on it.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <cmath>

namespace
{
using namespace MakeASound;

struct BrokenAutomationParams : ParameterGroup
{
    BrokenAutomationParams() { add(drive); }

    FloatParam drive {"Drive", 0.f, 1.f, 0.25f};
};

struct BrokenAutomationPlugin : StatePlugin<State<BrokenAutomationParams>>
{
    std::string_view name() const override { return "HostFixtureBrokenAutomation"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        const auto& input = context.mainInput();
        auto& output = context.mainOutput();

        if (!input.isEmpty()
            && input.getChannelPointers() != output.getChannelPointers())
            output.copyFrom(input);

        // The bug: NaN for any drive above 0.5.
        const auto gain = std::sqrt(1.f - 2.f * params.drive.get());

        for (auto channel = 0; channel < output.getNumChannels(); ++channel)
        {
            auto* samples = output.getChannelPointer(channel);

            for (auto i = 0; i < output.getNumSamples(); ++i)
                samples[i] *= gain;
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
        {.name = "HostFixtureBrokenAutomation",
         .category = Category::Effect,
         .pluginCode = "HfBa",
         .create = [] { return EA::makeOwned<BrokenAutomationPlugin>(); }});
    return module;
}

} // namespace MakeASound
