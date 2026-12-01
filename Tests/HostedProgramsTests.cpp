// Programs of a hosted VST3 (HostedProgramsChecks.h has the cases): the
// program-change parameter and the program list on the root unit's IUnitInfo
// that HostFixturePrograms' adapter publishes, named, current and selectable,
// and none on HostFixtureAutomation, which has no programs.

#include "HostedProgramsChecks.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR
#error "MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR must name the programs fixture's folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR
#error "MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR must name the automation fixture's folder"
#endif

namespace HostedProgramsTests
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
        (std::filesystem::path(folder) / "VST3" / (std::string(name) + ".vst3"))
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

auto tPrograms = test("HostedVST3/factoryPresetsAreProgramsTheHostSelects") = []
{
    const auto formats = DefaultFormats();
    auto plugin =
        load(formats, MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR, "HostFixturePrograms");
    check(plugin != nullptr);

    if (plugin == nullptr)
        return;

    // JUCE's program-change parameter, listed after the plugin's own.
    const auto program = indexNamed(*plugin, "Factory Presets");
    check(program == plugin->parameters().size() - 1);
    check(program >= 0
          && plugin->parameters().entry(program).hostId == juceVst3ProgramId);

    programsAreSelectable(*plugin);
};

auto tNone = test("HostedVST3/aPluginWithoutProgramsHasNone") = []
{
    const auto formats = DefaultFormats();
    auto plugin = load(
        formats, MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR, "HostFixtureAutomation");
    check(plugin != nullptr);

    if (plugin != nullptr)
        noProgramsAreNone(*plugin);
};

} // namespace HostedProgramsTests
