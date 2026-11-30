// HostFixtureBrokenNaN: a stereo effect with one bug on purpose, for the
// validator's self-tests: the first sample of every block it outputs is NaN.
// "Audio processing" must fail on it.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <limits>

namespace
{
using namespace MakeASound;

struct BrokenNaNPlugin : Plugin
{
    std::string_view name() const override { return "HostFixtureBrokenNaN"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        auto& output = context.mainOutput();
        const auto& input = context.mainInput();

        if (!input.isEmpty()
            && input.getChannelPointers() != output.getChannelPointers())
            output.copyFrom(input);

        if (!output.isEmpty())
            output.getChannelPointer(0)[0] = std::numeric_limits<float>::quiet_NaN();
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
    module.plugins.add({.name = "HostFixtureBrokenNaN",
                        .category = Category::Effect,
                        .pluginCode = "HfNa",
                        .create = [] { return EA::makeOwned<BrokenNaNPlugin>(); }});
    return module;
}

} // namespace MakeASound
