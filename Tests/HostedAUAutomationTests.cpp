// Sample-accurate automation into a hosted Audio Unit: a ProcessContext's
// paramChanges reach HostFixtureAutomation's component as
// AudioUnitScheduleParameters events at their sample offsets, a ramp as a
// ramped event (HostedAutomationChecks.h has the cases); the scheduled events
// are sized from the parameters at prepare(), the audio thread's values take one
// event per parameter however often they are set, and what has no room is
// counted rather than lost silently. The component is the fixture's own,
// registered in this process; the registry is never searched.

#include "HostedAutomationChecks.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>
#include <MakeASound/Hosting/AU/HostedAudioUnit.h>
#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>

#include <dlfcn.h>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR
#error "MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR must name the automation fixture's folder"
#endif

namespace HostedAUAutomationTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;
using namespace HostedAutomationChecks;

namespace
{
constexpr auto fixtureName = "HostFixtureAutomation";

// The fixture's component, out of its bundle's binary, registered once.
AudioComponent registeredFixture()
{
    using Factory = void* (*)(const AudioComponentDescription*);
    static auto component = AudioComponent {};

    if (component != nullptr)
        return component;

    auto binary = eacp::FilePath(MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR) / "AU"
                  / (std::string(fixtureName) + ".component") / "Contents" / "MacOS"
                  / fixtureName;
    auto* module = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
    check(module != nullptr);

    auto* symbol = module != nullptr ? dlsym(module, "MakeASoundAUFactory") : nullptr;
    auto factory = reinterpret_cast<Factory>(symbol);
    check(factory != nullptr);

    if (factory == nullptr)
        return nullptr;

    auto description =
        AudioComponentDescription {.componentType = kAudioUnitType_Effect,
                                   .componentSubType = FourCC("HfAt").toUint32(),
                                   .componentManufacturer = FourCC("MkTs").toUint32()};

    component = AudioComponentRegister(
        &description,
        CFSTR("MakeASound Tests: Host Fixture Automation"),
        0x10000,
        reinterpret_cast<AudioComponentFactoryFunction>(factory));
    return component;
}

OwningPointer<HostedPlugin> loadFixture()
{
    auto component = registeredFixture();

    if (component == nullptr)
        return {};

    auto description = Hosting::PluginDescription();
    description.name = fixtureName;

    auto loaded = loadAudioUnit(component, description, {});
    check(loaded.error.empty());
    return std::move(loaded.plugin);
}

template <typename Case>
void withFixture(Case&& run)
{
    auto plugin = loadFixture();
    check(plugin != nullptr);

    if (plugin != nullptr)
        run(*plugin);
}

auto tSteps = test("HostedAU/automationStepsLandAtTheirSampleOffsets") = []
{ withFixture([](HostedPlugin& plugin) { stepsLandAtTheirOffsets(plugin, linear); }); };

auto tRamps = test("HostedAU/automationRampsFollowTheirLine") = []
{ withFixture([](HostedPlugin& plugin) { rampsFollowTheirLine(plugin, linear); }); };

auto tCut = test("HostedAU/aStepCutsAnAutomationRampShort") = []
{ withFixture([](HostedPlugin& plugin) { aStepCutsARampShort(plugin, linear); }); };

auto tOrder = test("HostedAU/audioThreadValuesComeBeforeAutomation") = []
{
    withFixture([](HostedPlugin& plugin)
                { audioThreadValuesComeFirst(plugin, linear); });
};

// The scheduled events are sized from the parameters: one each for the audio
// thread and a full paramChanges past them, and a parameter set a thousand
// times in one block takes one event, its last value.
auto tCapacity = test("HostedAU/audioThreadValuesTakeOneEventPerParameter") = []
{
    withFixture(
        [](HostedPlugin& plugin)
        {
            auto rig = Rig(plugin);
            auto* unit = dynamic_cast<HostedAudioUnit*>(&plugin);
            check(unit != nullptr);

            if (!rig.ready() || unit == nullptr)
                return;

            check(unit->scheduledCapacity()
                  == plugin.parameters().size()
                         + ProcessContext::defaultParameterChangeCapacity);

            auto accepted = 0;

            for (auto i = 0; i < 1000; ++i)
                accepted += plugin.setParameterFromAudioThread(rig.a, (i % 10) / 10.f)
                                ? 1
                                : 0;

            check(accepted == 1000);

            plugin.setParameterFromAudioThread(rig.a, 0.625f);
            runAndCheck(rig, {}, 0.625f, 0.f, linear, "the last of a thousand values");
            check(plugin.takeDroppedParameterChanges() == 0);
        });
};

// More changes than the block's events hold: what fits is scheduled, and the
// rest is counted.
auto tOverflow = test("HostedAU/automationPastTheScheduledRoomIsCounted") = []
{
    withFixture(
        [](HostedPlugin& plugin)
        {
            constexpr auto numSamples = 2048;
            constexpr auto numChanges = 1100;

            auto rig = Rig(plugin, numSamples, numSamples);
            auto* unit = dynamic_cast<HostedAudioUnit*>(&plugin);

            if (!rig.ready() || unit == nullptr)
                return;

            auto changes = ParameterChanges();

            for (auto i = 0; i < numChanges; ++i)
                changes.add(ParameterChange {
                    .index = rig.a, .sampleOffset = i, .value = (i % 2) * 0.5f});

            rig.run(changes);
            check(plugin.takeDroppedParameterChanges()
                  == numChanges - unit->scheduledCapacity());
        });
};
} // namespace
} // namespace HostedAUAutomationTests
