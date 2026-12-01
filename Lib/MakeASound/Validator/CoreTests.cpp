#include "CoreTests.h"
#include "AllocationCheck.h"
#include "BusTests.h"
#include "DpiAwareness.h"
#include "EditorTests.h"
#include "ParameterTests.h"
#include "ProcessingTests.h"
#include "Signal.h"
#include "TestContext.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>

namespace MakeASound::Validator
{

namespace
{
using Clock = std::chrono::steady_clock;

std::int64_t elapsedMs(Clock::time_point start)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()
                                                                 - start)
        .count();
}

// The first rate and block size the run asks for, the spec of the tests that
// process at one spec only.
double firstRate(const TestContext& test)
{
    const auto& rates = test.options().sampleRates;
    return rates.empty() ? 48000.0 : rates[0];
}

int firstBlockSize(const TestContext& test)
{
    const auto& sizes = test.options().blockSizes;
    return sizes.empty() ? 512 : sizes[0];
}

// What a block's outputs held that no host should be handed.
struct BadSamples
{
    void count(const ProcessContext& context) noexcept
    {
        for (const auto& output: context.outputs)
        {
            nans += countNaNs(output);
            infs += countInfs(output);
            subnormals += countSubnormals(output);
        }
    }

    int nans = 0;
    int infs = 0;
    int subnormals = 0;
};

// One block as pluginval drives it: fresh noise in, and for a plugin that takes
// notes a note on in the first block and its note off in the last.
void runBlock(TestContext& test,
              Plugin& plugin,
              ProcessContext& context,
              int block,
              int lastBlock) noexcept
{
    context.clearMidi();
    test.fillNoise(context);

    if (test.takesNotes() && !context.midiIn.empty())
    {
        if (block == 0)
            context.midiIn[0].add(MIDI::Event::noteOn(0, 60, 0.8f, 0));
        else if (block == lastBlock)
            context.midiIn[0].add(MIDI::Event::noteOff(0, 60, 0.f, 0));
    }

    plugin.process(context);
}

void openCold(TestContext& test)
{
    const auto start = Clock::now();
    auto loaded = test.loadInstance();
    const auto elapsed = elapsedMs(start);

    test.expect(loaded.plugin != nullptr, "the plugin loads: " + loaded.error);
    test.log("Time taken to open plugin (cold): " + std::to_string(elapsed) + " ms");
}

void openWarm(TestContext& test)
{
    {
        auto first = test.loadInstance();
        test.expect(first.plugin != nullptr, "the plugin loads: " + first.error);
    }

    const auto start = Clock::now();
    auto second = test.loadInstance();
    const auto elapsed = elapsedMs(start);

    test.expect(second.plugin != nullptr,
                "the plugin loads a second time: " + second.error);
    test.log("Time taken to open plugin (warm): " + std::to_string(elapsed) + " ms");
}

void pluginInfo(TestContext& test)
{
    const auto& described = test.description();
    auto& plugin = test.plugin();
    const auto layout = plugin.getBusLayout();

    test.log("Plugin name: " + std::string(plugin.name()));
    test.log("Manufacturer: " + described.vendor);
    test.log("Version: " + described.version);
    test.log("Format: " + std::string(Miro::enumToString(described.format)));
    test.log("Category: " + described.category + " (" + described.subCategories
             + ")");
    test.log("Class id: " + described.classId);
    test.log("Audio buses: " + std::to_string(layout.inputs.size()) + " in, "
             + std::to_string(layout.outputs.size())
             + " out; MIDI: " + std::to_string(layout.midiInputs.size()) + " in, "
             + std::to_string(layout.midiOutputs.size()) + " out");
    test.log("Parameters: " + std::to_string(plugin.parameters().size()));
    test.log("Has editor: " + std::string(described.hasEditor ? "yes" : "no"));

    test.expect(!plugin.name().empty(), "the plugin has a name");
    test.expect(!layout.outputs.empty() || !layout.midiOutputs.empty(),
                "the plugin has an audio or a MIDI output");

    // Latency and tail are asked of a prepared plugin.
    test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));
    test.log("Latency: " + std::to_string(plugin.latencySamples()) + " samples");

    const auto tail = plugin.tailSamples();
    test.log("Tail: "
             + (tail == Plugin::infiniteTail ? std::string("infinite")
                                             : std::to_string(tail) + " samples"));
    test.expect(plugin.latencySamples() >= 0, "the latency is not negative");
    test.expect(tail >= 0, "the tail is not negative");
}

// pluginval's PluginPrgramsTest: every program's name, then five random program
// changes and the starting one back, logged as it logs them (its leading blank
// line before "Changing program" left out, as "Plugin info" leaves its own).
// Nothing is expected: a plugin passes by surviving it. The changes come from
// this test's own sequence.
void pluginPrograms(TestContext& test)
{
    auto& plugin = test.plugin();
    const auto numPrograms = plugin.numPrograms();
    test.log("Num programs: " + std::to_string(numPrograms));

    for (auto i = 0; i < numPrograms; ++i)
        test.logVerbose("Program " + std::to_string(i)
                        + " name: " + plugin.programName(i));

    test.log("All program names checked");

    if (numPrograms <= 0)
        return;

    test.log("Changing program");
    const auto currentProgram = plugin.currentProgram();
    auto& random = test.random();

    for (auto i = 0; i < 5; ++i)
    {
        const auto programNum = random.nextInt(numPrograms);
        test.logVerbose("Changing program to: " + std::to_string(programNum));
        plugin.setCurrentProgram(programNum);
    }

    if (currentProgram >= 0)
    {
        test.logVerbose("Resetting program to: " + std::to_string(currentProgram));
        plugin.setCurrentProgram(currentProgram);
    }
    else
    {
        test.log("!!! WARNING: Current program is -1... Is this correct?");
    }
}

// A hosted plugin's whole state as JUCE's host keeps it, so as pluginval saves,
// restores and compares it: the component's chunk and, for a VST3, the
// controller's (getStateInformation writes both, setStateInformation gives the
// component's to the component and the controller, then the controller's own).
struct HostState
{
    bool operator==(const HostState&) const = default;

    int size() const noexcept
    {
        return static_cast<int>(component.size() + controller.size());
    }

    std::string component;
    std::string controller;
};

HostState saveHostState(Hosting::HostedPlugin& plugin)
{
    return {.component = plugin.saveState(StateContext::Session),
            .controller = plugin.saveControllerState()};
}

// Both halves back, in JUCE's order; each re-reads every parameter's value.
void loadHostState(Hosting::HostedPlugin& plugin, const HostState& state)
{
    plugin.loadState(state.component, StateContext::Session);
    plugin.loadControllerState(state.controller);
}

// The parameters pluginval's state tests touch: the automatable ones but the
// bypass (getNonBypassAutomatableParameters).
Vector<int> nonBypassAutomatable(const Plugin& plugin)
{
    auto indices = Vector<int>();
    const auto& list = plugin.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].isAutomatable() && !list[i].isBypass())
            indices.add(i);

    return indices;
}

// A normalised value set as JUCE's hosted parameters set it (setValue): linear
// over the plain range and never snapped to a step. pluginval's state tests
// depend on a plugin seeing values between its steps; setNormalized would round
// them onto the grid first.
void setUnsnapped(Parameter& parameter, float normalised) noexcept
{
    const auto low = parameter.minValue();
    const auto high = parameter.maxValue();
    parameter.setValue(low + std::clamp(normalised, 0.f, 1.f) * (high - low));
}

// JUCE's isDiscrete() for a hosted parameter: a VST3 one with a step count, an
// AU one with the Indexed or the Boolean unit (whether or not it has value
// strings), which for every hosted format is a parameter with steps.
bool isDiscreteAsHosted(const Parameter& parameter) noexcept
{
    return parameter.numSteps() > 0;
}

// The state tests whose effects on pluginval's shared instance later tests
// inherit, under their names and levels, so the catalogue and the replays agree.
constexpr auto pluginStateName = std::string_view("Plugin state");
constexpr auto pluginStateLevel = 2;
constexpr auto restorationName = std::string_view("Plugin state restoration");
constexpr auto restorationLevel = 6;

// Whether pluginval's run would have run the test named `name` before this one
// on the instance every test shares: at this strictness and not disabled. A
// --randomise run's order is not pluginval's anyway (its shuffle is JUCE's
// generator), so the catalogue's is assumed.
bool pluginvalRanBefore(const TestContext& test, std::string_view name, int level)
{
    return test.strictness() >= level && !isDisabled(test.options(), name);
}

// "Plugin state" as pluginval's run leaves the shared instance: the state saved,
// `values` set on the parameters at `indices`, the state restored. What the
// state does not hold (a MIDI-learn or controller-proxy parameter, a macro
// outside it) keeps its value from `values`.
void replayPluginState(Hosting::HostedPlugin& plugin,
                       const Vector<int>& indices,
                       const Vector<float>& values)
{
    const auto saved = saveHostState(plugin);
    const auto& list = plugin.parameters();

    for (auto i = 0; i < indices.size(); ++i)
        setUnsnapped(list[indices[i]], values[i]);

    loadHostState(plugin, saved);
}

// pluginval's: save, randomise, restore, and nothing expected of the values; a
// plugin passes by surviving it. Values a restore left outside [0, 1] are noted.
void pluginState(TestContext& test)
{
    auto& plugin = test.plugin();

    const auto saved = saveHostState(plugin);
    test.log("State: " + std::to_string(saved.size()) + " bytes");

    const auto& list = plugin.parameters();

    for (auto index: nonBypassAutomatable(plugin))
        setUnsnapped(list[index], test.randomNormalised(list[index]));

    loadHostState(plugin, saved);

    test.expect(true, "the plugin survives a save, random values and a restore");

    for (auto i = 0; i < list.size(); ++i)
    {
        const auto value = list[i].getNormalized();

        if (!std::isfinite(value) || value < 0.f || value > 1.f)
            test.log("Note: parameter \"" + list[i].name()
                     + "\" reads a normalised value outside [0, 1] after a "
                       "restore: "
                     + std::to_string(value));
    }
}

void automatableParameters(TestContext& test)
{
    auto& plugin = test.plugin();
    const auto& list = plugin.parameters();
    auto automatable = 0;

    for (auto i = 0; i < list.size(); ++i)
    {
        const auto& parameter = list[i];
        const auto normalised = parameter.getNormalized();
        const auto defaultNormalised =
            parameter.toNormalized(parameter.defaultValue());

        if (parameter.isAutomatable())
            ++automatable;

        test.logVerbose("Parameter " + std::to_string(i) + ": \"" + parameter.name()
                        + "\" id " + parameter.id() + ", label \""
                        + parameter.label() + "\", value "
                        + parameter.valueToText(parameter.getValue()) + ", default "
                        + std::to_string(defaultNormalised) + ", steps "
                        + std::to_string(parameter.numSteps())
                        + (parameter.isBoolean() ? ", boolean" : "")
                        + (parameter.isDiscrete() ? ", discrete" : "")
                        + (parameter.isAutomatable() ? ", automatable" : ""));

        test.expect(std::isfinite(normalised) && normalised >= 0.f
                        && normalised <= 1.f,
                    "parameter \"" + parameter.name()
                        + "\" has a normalised value in [0, 1]");
        test.expect(std::isfinite(defaultNormalised) && defaultNormalised >= 0.f
                        && defaultNormalised <= 1.f,
                    "parameter \"" + parameter.name()
                        + "\" has a normalised default in [0, 1]");
        test.expect(parameter.minValue() <= parameter.maxValue(),
                    "parameter \"" + parameter.name()
                        + "\" has a minimum no greater than its maximum");
    }

    test.log(std::to_string(list.size()) + " parameters, "
             + std::to_string(automatable) + " automatable");
}

void fuzzParameters(TestContext& test)
{
    auto& plugin = test.plugin();
    auto context =
        test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));
    const auto& list = plugin.parameters();
    constexpr auto rounds = 32;
    constexpr auto blocksPerRound = 4;
    auto bad = BadSamples();

    for (auto round = 0; round < rounds && !test.expired(); ++round)
    {
        test.randomiseParameters(plugin);

        test.onAudioThread(
            [&]
            {
                for (auto block = 0; block < blocksPerRound; ++block)
                {
                    // And a value from the audio thread, as a host's automation.
                    if (list.size() > 0)
                    {
                        const auto index = test.random().nextInt(list.size());
                        plugin.setParameterFromAudioThread(
                            index, test.randomNormalised(list[index]));
                    }

                    runBlock(test, plugin, context, block, blocksPerRound - 1);
                    bad.count(context);
                }
            });
    }

    // pluginval asks only that the plugin survive; what came out is logged.
    test.expect(true, "the plugin survives random parameter values");

    if (bad.nans + bad.infs > 0)
        test.log("Note: " + std::to_string(bad.nans) + " NaN and "
                 + std::to_string(bad.infs)
                 + " infinite samples came out under random parameter values");
}

// pluginval's (BasicTests.cpp, PluginStateTestRestoration): the plugin's own
// state saved and restored once, so every value reads what the plugin holds;
// then one parameter at a time, the automatable ones but the bypass, its value
// read, a random one set, that state restored, and the value read again within
// 0.1 of the first. Nothing is processed in between, so nothing the processor
// writes moves a value, and a parameter another one sets on a load passes as
// long as the restore puts it back where it was.
//
// What pluginval actually sets is not fresh: JUCE's UnitTest::getRandom() gives
// every test of a run the same sequence, and its "Plugin state" runs on the
// same instance just before, randomising the same parameters in the same order
// and restoring. So each parameter is set to the value it already holds when
// the state does not (a MIDI-learn or controller-proxy parameter, a macro
// outside the state), and that passes. This test plays "Plugin state" first
// with the values it then sets, to judge every plugin as pluginval does; when
// "Plugin state" is disabled or below the strictness, pluginval's instance never
// held those values, and neither does this one.
void pluginStateRestoration(TestContext& test)
{
    auto& plugin = test.plugin();

    // pluginval's instance is prepared by the processing tests run before it;
    // this one is too, but processes nothing.
    test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));

    const auto& list = plugin.parameters();
    const auto indices = nonBypassAutomatable(plugin);
    auto values = Vector<float>();

    for (auto index: indices)
        values.add(test.randomNormalised(list[index]));

    if (pluginvalRanBefore(test, pluginStateName, pluginStateLevel))
        replayPluginState(plugin, indices, values);

    const auto original = saveHostState(plugin);
    loadHostState(plugin, original);

    constexpr auto tolerance = 0.1f;

    for (auto i = 0; i < indices.size(); ++i)
    {
        if (test.expired())
            return;

        auto& parameter = list[indices[i]];
        const auto before = parameter.getNormalized();

        setUnsnapped(parameter, values[i]);
        loadHostState(plugin, original);

        const auto after = parameter.getNormalized();
        test.expect(std::abs(after - before) <= tolerance,
                    "parameter \"" + parameter.name()
                        + "\" is restored: " + std::to_string(after) + " where "
                        + std::to_string(before) + " was restored (within "
                        + std::to_string(tolerance) + ")");
    }

    if (test.strictness() >= 8)
    {
        const auto again = saveHostState(plugin);
        test.expect(again == original,
                    "the state saved after a restore is byte-identical to the "
                    "one restored ("
                        + std::to_string(again.size()) + " bytes where "
                        + std::to_string(original.size()) + " were restored)");
    }
}

// pluginval's (BasicTests.cpp, DiscreteParameterStateTest): for each discrete
// parameter of the automatable ones but the bypass, a value unlikely to be on a
// step (0.1 + 0.8 r) set, the state saved and restored at once, the value read;
// then a value 0.4 away set, the same state restored, the value read again, and
// the two reads within 0.0001. It catches a load that only writes a step it
// sees as changed (JUCE's AudioParameterBool assigned its own state), keeping
// the raw value otherwise, and a discrete parameter the state does not hold.
//
// pluginval's sequence is a fresh copy of the run's generator, so the n-th
// discrete parameter takes the n-th draw: the draw "Plugin state" gave the n-th
// parameter of the same list. The values cannot cross the run's earlier tests,
// but the instance does: after "Plugin state" and "Plugin state restoration"
// (both run before it at 8 unless disabled), a parameter the state does not
// hold keeps the value "Plugin state" set it to, which this test replays. 0.4
// apart from 0.1 to 0.9, the two values are always on different steps of a
// parameter of two or more, so the verdict on a plugin without that bug never
// depends on the draws.
void discreteParameterStateRestoration(TestContext& test)
{
    auto& plugin = test.plugin();
    test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));

    const auto& list = plugin.parameters();
    const auto indices = nonBypassAutomatable(plugin);

    // Copied before anything draws: pluginval's test starts the sequence over.
    auto sequence = test.random();

    if (pluginvalRanBefore(test, pluginStateName, pluginStateLevel)
        || pluginvalRanBefore(test, restorationName, restorationLevel))
    {
        auto values = Vector<float>();

        for (auto index: indices)
            values.add(test.randomNormalised(list[index]));

        replayPluginState(plugin, indices, values);
    }

    constexpr auto tolerance = 0.0001f;
    auto discrete = 0;

    for (auto index: indices)
    {
        auto& parameter = list[index];

        if (!isDiscreteAsHosted(parameter))
            continue;

        if (test.expired())
            return;

        ++discrete;

        const auto value = 0.1f + 0.8f * sequence.nextFloat();
        const auto otherValue = value < 0.5f ? value + 0.4f : value - 0.4f;

        setUnsnapped(parameter, value);
        const auto state = saveHostState(plugin);

        loadHostState(plugin, state);
        const auto restoredFromValue = parameter.getNormalized();

        setUnsnapped(parameter, otherValue);
        loadHostState(plugin, state);
        const auto restoredFromOtherValue = parameter.getNormalized();

        test.logVerbose(parameter.name() + ": set " + std::to_string(value)
                        + ", restored as " + std::to_string(restoredFromValue)
                        + "; set " + std::to_string(otherValue) + ", restored as "
                        + std::to_string(restoredFromOtherValue));

        test.expect(std::abs(restoredFromOtherValue - restoredFromValue)
                        <= tolerance,
                    "parameter \"" + parameter.name()
                        + "\" has a different value after restoring the same "
                          "state: "
                        + std::to_string(restoredFromValue) + " after "
                        + std::to_string(value) + ", "
                        + std::to_string(restoredFromOtherValue) + " after "
                        + std::to_string(otherValue));
    }

    test.logVerbose(std::to_string(discrete) + " discrete parameters");
}

void allocationsDuringProcess(TestContext& test)
{
    const auto& support = allocationChecking();

    if (!support.available)
        test.skip(support.reason);

    auto& plugin = test.plugin();
    auto context =
        test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));
    constexpr auto warmUpBlocks = 4;
    constexpr auto measuredBlocks = 32;
    auto allocations = 0;

    test.onAudioThread(
        [&]
        {
            // Unmeasured: a plugin may settle anything lazy in its first blocks.
            for (auto block = 0; block < warmUpBlocks; ++block)
                runBlock(test, plugin, context, block, -1);

            allocations = allocationsIn(
                [&]
                {
                    for (auto block = 0; block < measuredBlocks; ++block)
                        runBlock(test, plugin, context, block, measuredBlocks - 1);
                });
        });

    test.expect(allocations == 0,
                "process() touched the heap " + std::to_string(allocations)
                    + " times over " + std::to_string(measuredBlocks) + " blocks");
}
} // namespace

Catalogue coreTests()
{
    auto tests = Catalogue();

    tests.add({.name = "Open plugin (cold)",
               .level = 1,
               .description = "Loads the plugin and times it.",
               .run = openCold});

    tests.add({.name = "Open plugin (warm)",
               .level = 1,
               .description =
                   "Loads the plugin a second time, its module already loaded, "
                   "and times that.",
               .run = openWarm});

    tests.add({.name = "Plugin info",
               .level = 1,
               .description = "Logs what the plugin says it is: its name, buses, "
                              "parameters, latency and tail.",
               .run = pluginInfo});

    tests.add({.name = "Plugin programs",
               .level = 2,
               .description = "Logs how many programs the plugin has and, in a "
                              "verbose run, each one's name, then selects five at "
                              "random and the starting one again.",
               .run = pluginPrograms});

    // "Editor" and "Open editor whilst processing", which pluginval's
    // BasicTests.cpp registers right after "Plugin programs".
    tests.add(editorTest());
    tests.add(editorWhilstProcessingTest());

    tests.add({.name = std::string(pluginStateName),
               .level = pluginStateLevel,
               .description = "Saves the state, randomises every automatable "
                              "parameter but the bypass and restores the saved "
                              "state.",
               .run = pluginState});

    tests.add({.name = "Automatable Parameters",
               .level = 2,
               .description = "Reads every parameter's info, value and range; a "
                              "verbose run logs each one.",
               .run = automatableParameters});

    tests.add(audioProcessingTest());
    tests.add(nonReleasingAudioProcessingTest());

    tests.add({.name = "Fuzz parameters",
               .level = 6,
               .thread = TestThread::background,
               .description = "Processes while every parameter takes random values "
                              "from the message thread and one from the audio "
                              "thread per block.",
               .levelNotes = {{.fromLevel = 8,
                               .text = "Two-state parameters take values between "
                                       "their states too."}},
               .run = fuzzParameters});

    tests.add({.name = std::string(restorationName),
               .level = restorationLevel,
               .thread = TestThread::background,
               .description = "For each automatable parameter but the bypass: "
                              "reads its value, sets a random one (the one "
                              "\"Plugin state\" set before it when that runs, as "
                              "pluginval's shared sequence does), restores the "
                              "plugin's "
                              "saved state and expects the value back within "
                              "0.1.",
               .levelNotes = {{.fromLevel = 8,
                               .text = "The state saved after the restore must be "
                                       "byte-identical to the one restored."}},
               .run = pluginStateRestoration});

    tests.add({.name = "Discrete parameter state restoration",
               .level = 8,
               .thread = TestThread::background,
               .description = "For each discrete automatable parameter but the "
                              "bypass: sets a value between its steps, saves the "
                              "state and restores it twice, once unchanged and "
                              "once after setting a value 0.4 away, and expects "
                              "the same value both times.",
               .run = discreteParameterStateRestoration});

    // "Automation", "Parameters" and "Parameter thread safety", after the
    // state tests as in pluginval's BasicTests.cpp, which registers "Editor
    // Automation" after "Automation" and "Background thread state" after
    // "Parameters".
    for (auto& test: parameterTests())
    {
        const auto name = test.name;
        tests.add(std::move(test));

        if (name == "Automation")
            tests.add(editorAutomationTest());
        else if (name == "Parameters")
            tests.add(backgroundThreadStateTest());
    }

    // pluginval's LocaleTest.cpp registers after BasicTests.cpp.
    tests.add(localeTest());

    // "Basic bus" and "Bus layout processing": BusTests.cpp registers after
    // LocaleTest.cpp.
    for (auto& test: busTests())
        tests.add(std::move(test));

    // EditorTests.cpp registers after BusTests.cpp: "Editor stress", then
    // "Editor DPI Awareness" where JUCE builds it (Windows).
    tests.add(editorStressTest());

    if (hasDpiAwarenessTest())
        tests.add(editorDpiAwarenessTest());

    tests.add({.name = "Allocations during process",
               .level = 9,
               .thread = TestThread::background,
               .description = "Processes 32 blocks with the heap banned on the "
                              "audio thread; no allocation or free may happen. "
                              "Skipped where this process cannot watch the heap.",
               .run = allocationsDuringProcess});

    tests.add(largerThanPreparedBlockSizeTest());

    return tests;
}

} // namespace MakeASound::Validator
