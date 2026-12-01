// Programs of a hosted CLAP plugin (HostedProgramsChecks.h has the cases): the
// presets HostFixturePrograms' module reports through its preset-discovery
// factory, in its one location of kind PLUGIN, loaded through clap.preset-load;
// the discovery itself, keyed by index; and none on HostFixtureAutomation,
// whose module's provider declares no location.

#include "HostedProgramsChecks.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>
#include <MakeASound/Hosting/CLAP/CLAPHostedPlugin.h>

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR
#error "MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR must name the programs fixture's folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR
#error "MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR must name the automation fixture's folder"
#endif

namespace HostedCLAPProgramsTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;
using namespace HostedProgramsChecks;

namespace
{
struct DefaultFormats : FormatManager
{
    DefaultFormats() { addDefaultFormats(); }
};

OwningPointer<HostedPlugin>
    load(const FormatManager& formats, const char* folder, const char* name)
{
    const auto path =
        (std::filesystem::path(folder) / "CLAP" / (std::string(name) + ".clap"))
            .string();

    auto scan = formats.scanTarget(path).scan;
    check(scan.classes.size() == 1);

    if (scan.classes.empty())
        return {};

    auto loaded = formats.load(scan.classes[0], {.name = "Hosting Tests"});
    check(loaded.error.empty());
    return std::move(loaded.plugin);
}
} // namespace

auto tPrograms = test("HostedCLAP/factoryPresetsAreProgramsTheHostSelects") = []
{
    const auto formats = DefaultFormats();
    auto plugin =
        load(formats, MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR, "HostFixturePrograms");
    check(plugin != nullptr);

    if (plugin == nullptr)
        return;

    // CLAP has no program parameter.
    check(indexNamed(*plugin, "Factory Presets") < 0);

    // Nothing loaded yet: the plugin has not said which preset it is on.
    check(plugin->currentProgram() == -1);
    plugin->setCurrentProgram(0);
    programsAreSelectable(*plugin);
};

// What the module's provider reports, read directly: each program keyed by its
// index, and only for the plugin it belongs to.
auto tDiscovery = test("HostedCLAP/presetDiscoveryKeysEachProgramByIndex") = []
{
    const auto formats = DefaultFormats();
    auto plugin =
        load(formats, MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR, "HostFixturePrograms");
    auto* hosted = dynamic_cast<CLAPHostedPlugin*>(plugin.get());
    check(hosted != nullptr);

    if (hosted == nullptr)
        return;

    const auto* module = hosted->clapModule().get();
    const auto presets =
        discoverCLAPPresets(module, hosted->clapPlugin()->desc->id, "Hosting Tests");

    check(presets.size() == 3);

    if (presets.size() == 3)
    {
        check(presets[0].name == "Unity" && presets[0].loadKey == "0");
        check(presets[1].name == "Half" && presets[1].loadKey == "1");
        check(presets[2].name == "Quiet" && presets[2].loadKey == "2");
    }

    check(discoverCLAPPresets(module, "not.this.plugin", "Hosting Tests").empty());
    check(discoverCLAPPresets(nullptr, "any", "Hosting Tests").empty());
};

auto tNone = test("HostedCLAP/aPluginWithoutProgramsHasNone") = []
{
    const auto formats = DefaultFormats();
    auto plugin = load(
        formats, MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR, "HostFixtureAutomation");
    check(plugin != nullptr);

    if (plugin != nullptr)
        noProgramsAreNone(*plugin);
};

} // namespace HostedCLAPProgramsTests
