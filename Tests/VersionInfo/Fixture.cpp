// VersionInfoFixture and VersionInfoFour: a plugin that does nothing, built on
// Windows by Tests/VersionInfo/CMakeLists.txt with two identities, so
// Tests/VersionInfoTests-Windows.cpp can read the VERSIONINFO each binary was
// given. It is
// never installed or loaded.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace
{
using namespace MakeASound;

struct FixturePlugin : Plugin
{
    std::string_view name() const override { return "VersionInfoFixture"; }

    void prepare(const ProcessSpec&) override {}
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
    module.plugins.add({.name = "VersionInfoFixture",
                        .category = Category::Effect,
                        .pluginCode = "VsIn",
                        .create = [] { return EA::makeOwned<FixturePlugin>(); }});
    return module;
}

} // namespace MakeASound
