// The input on the main output and on "Copy", and its mono average on "Sum".

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace MakeASoundExamples
{
using namespace MakeASound;

struct MultiOutPlugin : Plugin
{
    std::string_view name() const override { return "MultiOut"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::stereoInOut();
        layout.outputs.add({"Copy", 2, false});
        layout.outputs.add({"Sum", 1, false});
        return layout;
    }

    void prepare(const ProcessSpec&) override {}

    // The main output already holds the input.
    void process(ProcessContext& context) noexcept override
    {
        const auto& main = context.mainOutput();

        if (context.outputs.size() > 1)
            context.outputs[1].copyFrom(main);

        if (context.outputs.size() < 3 || context.outputs[2].getNumChannels() < 1
            || main.getNumChannels() < 2)
            return;

        auto sum = context.outputs[2].getChannel(0);
        auto left = main.getChannel(0);
        auto right = main.getChannel(1);

        for (auto i = 0; i < main.getNumSamples(); ++i)
            sum[i] = 0.5f * (left[i] + right[i]);
    }
};

} // namespace MakeASoundExamples

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound";
    module.manufacturerCode = "MkAS";
    module.plugins.add(
        {.name = "MultiOut",
         .category = Category::Effect,
         .pluginCode = "MOut",
         .create = [] { return EA::makeOwned<MakeASoundExamples::MultiOutPlugin>(); }});
    return module;
}

} // namespace MakeASound
