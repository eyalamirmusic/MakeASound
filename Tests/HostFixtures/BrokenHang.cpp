// HostFixtureBrokenHang: a stereo effect with one bug on purpose, for the
// validator's self-tests: process() never returns (it sleeps for ten minutes
// at a time), so a test that processes runs past any timeout and its worker
// must be killed. It loads, describes itself and saves state like any other;
// run only out of process, through MSValidator's workers.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <chrono>
#include <thread>

namespace
{
using namespace MakeASound;

struct BrokenHangPlugin : Plugin
{
    std::string_view name() const override { return "HostFixtureBrokenHang"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        if (context.mainOutput().isEmpty())
            return;

        while (true)
            std::this_thread::sleep_for(std::chrono::minutes(10));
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
    module.plugins.add({.name = "HostFixtureBrokenHang",
                        .category = Category::Effect,
                        .pluginCode = "HfHa",
                        .create = [] { return EA::makeOwned<BrokenHangPlugin>(); }});
    return module;
}

} // namespace MakeASound
