// HostFixtureBrokenExitCrash: a clean stereo effect that crashes on its way
// out, for the validator's self-tests. Every test passes it, but once it has
// been prepared its module stays loaded for good (pinModule) and a static
// object's destructor writes through a null pointer, so the process that
// prepared it crashes at exit, after its last test reported. A scan never
// prepares, so the scan workers exit cleanly. Run only out of process, through
// MSValidator's workers.

#include "BrokenExitCrash.h"

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <atomic>

namespace
{
using namespace MakeASound;

std::atomic<bool> armed {false};

// Destroyed at exit, after main returns: the module is pinned by then, so this
// runs at exit on every platform rather than when the host unloads the module.
struct CrashAtExit
{
    ~CrashAtExit()
    {
        if (!armed.load())
            return;

        volatile auto* volatile nowhere = static_cast<int*>(nullptr);
        *nowhere = 1;
    }
};

CrashAtExit crashAtExit;

struct BrokenExitCrashPlugin : Plugin
{
    std::string_view name() const override { return "HostFixtureBrokenExitCrash"; }

    // On the message thread, where pinning may allocate.
    void prepare(const ProcessSpec&) override
    {
        if (!armed.exchange(true))
            HostFixtures::pinModule();
    }

    void process(ProcessContext&) noexcept override {}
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
        {.name = "HostFixtureBrokenExitCrash",
         .category = Category::Effect,
         .pluginCode = "HfEx",
         .create = [] { return EA::makeOwned<BrokenExitCrashPlugin>(); }});
    return module;
}

} // namespace MakeASound
