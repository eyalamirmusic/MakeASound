// HostFixtureBrokenCrash: a stereo effect with one bug on purpose, for the
// validator's self-tests: process() writes through a null pointer, a real
// access violation as a plugin really crashes. It loads, describes itself and
// saves state like any other, so only the tests that process crash on it; run
// only out of process, through MSValidator's workers.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace
{
using namespace MakeASound;

struct BrokenCrashPlugin : Plugin
{
    std::string_view name() const override { return "HostFixtureBrokenCrash"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        if (context.mainOutput().isEmpty())
            return;

        volatile auto* volatile nowhere = static_cast<int*>(nullptr);
        *nowhere = 1;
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
        {.name = "HostFixtureBrokenCrash",
         .category = Category::Effect,
         .pluginCode = "HfCr",
         .create = [] { return EA::makeOwned<BrokenCrashPlugin>(); }});
    return module;
}

} // namespace MakeASound
