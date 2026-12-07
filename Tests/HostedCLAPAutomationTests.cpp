// Sample-accurate automation into a hosted CLAP plugin: a ProcessContext's
// paramChanges reach HostFixtureAutomation as CLAP_EVENT_PARAM_VALUE events at
// their sample offsets, a ramp as a step every HostedPlugin::rampStepSamples
// (HostedAutomationChecks.h has the cases), and what the input list has no room
// for is counted rather than lost silently.

#include "HostedAutomationChecks.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>

#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR
#error "MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR must name the automation fixture's folder"
#endif

namespace HostedCLAPAutomationTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;
using namespace HostedAutomationChecks;

namespace
{
constexpr auto rampStep = HostedPlugin::rampStepSamples;

struct DefaultFormats : FormatManager
{
    DefaultFormats() { addDefaultFormats(); }
};

OwningPointer<HostedPlugin> loadFixture(const FormatManager& formats)
{
    const auto path = (eacp::FilePath(MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR)
                       / "CLAP" / "HostFixtureAutomation.clap")
                          .str();

    auto scan = formats.scanTarget(path).scan;
    check(scan.classes.size() == 1);

    if (scan.classes.empty())
        return {};

    auto loaded = formats.load(scan.classes[0], {.name = "Hosting Tests"});
    check(loaded.error.empty());
    return std::move(loaded.plugin);
}

template <typename Case>
void withFixture(Case&& run)
{
    const auto formats = DefaultFormats();
    auto plugin = loadFixture(formats);
    check(plugin != nullptr);

    if (plugin != nullptr)
        run(*plugin);
}

auto tSteps = test("HostedCLAP/automationStepsLandAtTheirSampleOffsets") = []
{ withFixture([](HostedPlugin& plugin) { stepsLandAtTheirOffsets(plugin, rampStep); }); };

auto tRamps = test("HostedCLAP/automationRampsArriveAsSteps") = []
{ withFixture([](HostedPlugin& plugin) { rampsFollowTheirLine(plugin, rampStep); }); };

auto tCut = test("HostedCLAP/aStepCutsAnAutomationRampShort") = []
{ withFixture([](HostedPlugin& plugin) { aStepCutsARampShort(plugin, rampStep); }); };

auto tOrder = test("HostedCLAP/audioThreadValuesComeBeforeAutomation") = []
{
    withFixture([](HostedPlugin& plugin)
                { audioThreadValuesComeFirst(plugin, rampStep); });
};

// More steps than the input list keeps for automation: what fits goes, and the
// rest is counted.
auto tOverflow = test("HostedCLAP/automationPastTheListsRoomIsCounted") = []
{
    withFixture(
        [](HostedPlugin& plugin)
        {
            constexpr auto numSamples = 4096;
            constexpr auto numChanges = 2100;
            constexpr auto room = 2 * ProcessContext::defaultParameterChangeCapacity;

            auto rig = Rig(plugin, numSamples, numSamples);

            if (!rig.ready())
                return;

            auto changes = ParameterChanges();

            for (auto i = 0; i < numChanges; ++i)
                changes.add(ParameterChange {
                    .index = rig.a, .sampleOffset = i, .value = (i % 2) * 0.5f});

            rig.run(changes);
            check(plugin.takeDroppedParameterChanges() == numChanges - room);
            check(plugin.takeDroppedParameterChanges() == 0);
        });
};
} // namespace
} // namespace HostedCLAPAutomationTests
