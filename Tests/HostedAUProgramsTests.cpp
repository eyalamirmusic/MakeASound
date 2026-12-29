// Programs of a hosted Audio Unit (HostedProgramsChecks.h has the cases): the
// factory presets HostFixturePrograms' component publishes, numbered by index,
// with PresentPreset selecting; and none on HostFixtureAutomation. The
// components are the fixtures' own, registered in this process; the registry
// is never searched.

#include "HostedProgramsChecks.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>
#include <MakeASound/Hosting/AU/HostedAudioUnit.h>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>

#include <dlfcn.h>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR
#error "MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR must name the programs fixture's folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR
#error "MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR must name the automation fixture's folder"
#endif

namespace HostedAUProgramsTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;
using namespace HostedProgramsChecks;

namespace
{
// A fixture's component, out of its bundle's binary, registered in this process
// and taken directly.
AudioComponent registerFixture(const char* folder,
                               const char* name,
                               FourCC subtype,
                               CFStringRef registeredName)
{
    using Factory = void* (*)(const AudioComponentDescription*);

    auto binary = eacp::FilePath(folder) / "AU"
                  / (std::string(name) + ".component") / "Contents" / "MacOS" / name;
    auto* module = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
    check(module != nullptr);

    auto* symbol =
        module != nullptr ? dlsym(module, "MakeASoundAUFactory") : nullptr;
    auto factory = reinterpret_cast<Factory>(symbol);
    check(factory != nullptr);

    if (factory == nullptr)
        return nullptr;

    auto description = AudioComponentDescription {
        .componentType = kAudioUnitType_Effect,
        .componentSubType = subtype.toUint32(),
        .componentManufacturer = FourCC("MkTs").toUint32()};

    return AudioComponentRegister(
        &description,
        registeredName,
        0x10000,
        reinterpret_cast<AudioComponentFactoryFunction>(factory));
}

AudioComponent programsComponent()
{
    static const auto component =
        registerFixture(MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR,
                        "HostFixturePrograms",
                        "HfPg",
                        CFSTR("MakeASound Tests: Host Fixture Programs"));
    return component;
}

OwningPointer<HostedPlugin> load(AudioComponent component, const char* name)
{
    check(component != nullptr);

    if (component == nullptr)
        return {};

    auto description = Hosting::PluginDescription();
    description.name = name;

    auto loaded = loadAudioUnit(component, description, {});
    check(loaded.error.empty());
    return std::move(loaded.plugin);
}
} // namespace

auto tPrograms = test("HostedAU/factoryPresetsAreProgramsTheHostSelects") = []
{
    auto plugin = load(programsComponent(), "HostFixturePrograms");
    check(plugin != nullptr);

    if (plugin != nullptr)
        programsAreSelectable(*plugin);
};

// HostFixtureAutomation's component, which publishes no factory presets.
auto tNone = test("HostedAU/aPluginWithoutProgramsHasNone") = []
{
    static const auto component = registerFixture(
        MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR,
        "HostFixtureAutomation",
        "HfAt",
        CFSTR("MakeASound Tests: Host Fixture Automation (programs)"));
    auto plugin = load(component, "HostFixtureAutomation");
    check(plugin != nullptr);

    if (plugin != nullptr)
        noProgramsAreNone(*plugin);
};

} // namespace HostedAUProgramsTests
