// Sample-accurate automation into a hosted VST3: a ProcessContext's
// paramChanges reach HostFixtureAutomation at their sample offsets, as queue
// points (HostedAutomationChecks.h has the cases), and a step on every sample
// fits the fixed-room queues the host hands the plugin.

#include "HostedAutomationChecks.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>

#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR
#error "MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR must name the automation fixture's folder"
#endif

namespace HostedAutomationTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;
using namespace HostedAutomationChecks;

namespace
{
struct DefaultFormats : FormatManager
{
    DefaultFormats() { addDefaultFormats(); }
};

OwningPointer<HostedPlugin> loadFixture(const FormatManager& formats)
{
    const auto path = (eacp::FilePath(MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR)
                       / "VST3" / "HostFixtureAutomation.vst3")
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

auto tSteps = test("HostedVST3/automationStepsLandAtTheirSampleOffsets") = []
{ withFixture([](HostedPlugin& plugin) { stepsLandAtTheirOffsets(plugin, linear); }); };

auto tRamps = test("HostedVST3/automationRampsFollowTheirLine") = []
{ withFixture([](HostedPlugin& plugin) { rampsFollowTheirLine(plugin, linear); }); };

auto tCut = test("HostedVST3/aStepCutsAnAutomationRampShort") = []
{ withFixture([](HostedPlugin& plugin) { aStepCutsARampShort(plugin, linear); }); };

auto tOrder = test("HostedVST3/audioThreadValuesComeBeforeAutomation") = []
{
    withFixture([](HostedPlugin& plugin)
                { audioThreadValuesComeFirst(plugin, linear); });
};

// A step on every sample of a long block: each lands, none is lost, and the
// queue holds them in the room prepare() gave it. (Half the plugin side's own
// list, so the fixture's adapter drops none either.)
auto tDense = test("HostedVST3/automationOnEverySampleLandsWhole") = []
{
    withFixture(
        [](HostedPlugin& plugin)
        {
            constexpr auto numSamples = 512;
            auto rig = Rig(plugin, numSamples);

            if (!rig.ready())
                return;

            auto changes = ParameterChanges();
            auto previous = 0.f;

            for (auto i = 0; i < numSamples; ++i)
            {
                auto value = static_cast<float>(i % 7) / 7.f;
                changes.add(ParameterChange {.index = rig.a,
                                             .sampleOffset = i,
                                             .value = value,
                                             .previousValue = previous});
                previous = value;
            }

            runAndCheck(rig, changes, 0.f, 0.f, linear, "a step on every sample");
            check(plugin.takeDroppedParameterChanges() == 0);
        });
};
} // namespace
} // namespace HostedAutomationTests
