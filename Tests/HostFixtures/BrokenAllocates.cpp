// HostFixtureBrokenAllocates: a stereo effect with one bug on purpose, for the
// validator's self-tests: every block it replaces a scratch buffer on the heap,
// through operator new. "Allocations during process" must fail on it wherever
// the process can watch the heap.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <memory>

namespace
{
using namespace MakeASound;

struct BrokenAllocatesPlugin : Plugin
{
    std::string_view name() const override { return "HostFixtureBrokenAllocates"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        auto& output = context.mainOutput();
        const auto& input = context.mainInput();

        // Into a member, so the allocation escapes and no optimiser elides it.
        scratch = std::make_unique<float[]>(64);

        if (!input.isEmpty()
            && input.getChannelPointers() != output.getChannelPointers())
            output.copyFrom(input);
    }

    std::unique_ptr<float[]> scratch;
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
        {.name = "HostFixtureBrokenAllocates",
         .category = Category::Effect,
         .pluginCode = "HfAl",
         .create = [] { return EA::makeOwned<BrokenAllocatesPlugin>(); }});
    return module;
}

} // namespace MakeASound
