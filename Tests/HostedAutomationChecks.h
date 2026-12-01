#pragma once

// Sample-accurate automation into a hosted plugin, over any HostedPlugin: the
// cases HostedAutomationTests.cpp (VST3), HostedAUAutomationTests.cpp and
// HostedCLAPAutomationTests.cpp run over HostFixtureAutomation, whose left
// channel is parameter A's value at every sample and its right channel B's. A
// format with ramps (VST3, AU) must reproduce the list's line exactly; one
// without (CLAP) the steps ParameterChanges::forEachStep() makes of it.

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace HostedAutomationChecks
{
using namespace MakeASound;
using namespace MakeASound::Hosting;
using nano::check;

constexpr auto blockSize = 128;

// How a format follows a ramp: exactly, or as steps this many samples apart.
constexpr auto linear = 0;

inline int indexNamed(const Plugin& plugin, std::string_view name)
{
    const auto& list = plugin.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].name() == name)
            return i;

    return -1;
}

// The fixture prepared at 48 kHz for its own layout, with a context sized for
// it and room for `changeCapacity` changes, and its two parameters found.
struct Rig
{
    explicit Rig(HostedPlugin& pluginToUse,
                 int numSamplesToUse = blockSize,
                 int changeCapacity = ProcessContext::defaultParameterChangeCapacity)
        : plugin(pluginToUse)
        , numSamples(numSamplesToUse)
        , a(indexNamed(pluginToUse, "A"))
        , b(indexNamed(pluginToUse, "B"))
    {
        const auto layout = plugin.getBusLayout();
        context.prepare(layout, ProcessContext::defaultMidiCapacity, changeCapacity);

        for (auto i = 0; i < layout.inputs.size(); ++i)
            context.inputs[i].setSize(layout.inputs[i].numChannels, numSamples);

        for (auto i = 0; i < layout.outputs.size(); ++i)
            context.outputs[i].setSize(layout.outputs[i].numChannels, numSamples);

        plugin.prepare(
            {.sampleRate = 48000, .maxBlockSize = numSamples, .layout = layout});

        check(a >= 0 && b >= 0);
        check(!context.outputs.empty() && context.outputs[0].getNumChannels() == 2);
    }

    bool ready() const noexcept
    {
        return a >= 0 && b >= 0 && !context.outputs.empty()
               && context.outputs[0].getNumChannels() == 2;
    }

    // One block carrying `changes`, sorted here, over a silent input.
    void run(const ParameterChanges& changes)
    {
        context.paramChanges.clear();

        for (const auto& change: changes)
            context.paramChanges.add(change);

        context.paramChanges.sortByOffset();

        for (auto& input: context.inputs)
            input.clear();

        for (auto& output: context.outputs)
            output.clear();

        plugin.process(context);
        context.paramChanges.clear();
    }

    float sample(int channel, int i) const
    {
        return context.outputs[0].getChannelPointer(channel)[i];
    }

    HostedPlugin& plugin;
    ProcessContext context;
    int numSamples = 0;
    int a = -1;
    int b = -1;
};

// What the fixture must play for parameter `index` at `sample`: the list's own
// value for a format with ramps, the latest step at or before it for one
// following a ramp in steps `rampStep` apart.
inline float expectedAt(const ParameterChanges& changes,
                        int numSamples,
                        int index,
                        int sample,
                        float before,
                        int rampStep)
{
    if (rampStep == linear)
        return changes.valueAt(index, sample, before);

    auto value = before;
    auto latest = -1;

    changes.forEachStep(numSamples,
                        rampStep,
                        [&](int position, int offset, float stepValue, bool)
                        {
                            if (changes[position].index == index && offset <= sample
                                && offset >= latest)
                            {
                                latest = offset;
                                value = stepValue;
                            }
                        });

    return value;
}

// Every sample of both channels against what the list says, after one block
// carrying it. `before` is each parameter's value going in. Reports the first
// sample that differs.
inline void checkBlock(Rig& rig,
                       const ParameterChanges& sorted,
                       float beforeA,
                       float beforeB,
                       int rampStep,
                       const char* label)
{
    auto mismatches = 0;

    for (auto channel = 0; channel < 2; ++channel)
    {
        auto index = channel == 0 ? rig.a : rig.b;
        auto before = channel == 0 ? beforeA : beforeB;

        for (auto i = 0; i < rig.numSamples; ++i)
        {
            auto expected =
                expectedAt(sorted, rig.numSamples, index, i, before, rampStep);
            auto actual = rig.sample(channel, i);

            if (std::abs(actual - expected) > 1e-4f)
            {
                if (mismatches++ == 0)
                    std::printf("%s: channel %d sample %d is %g, expected %g\n",
                                label,
                                channel,
                                i,
                                static_cast<double>(actual),
                                static_cast<double>(expected));
            }
        }
    }

    check(mismatches == 0, label);
}

inline ParameterChanges sortedCopy(const ParameterChanges& changes)
{
    auto sorted = changes;
    sorted.sortByOffset();
    return sorted;
}

inline void runAndCheck(Rig& rig,
                        const ParameterChanges& changes,
                        float beforeA,
                        float beforeB,
                        int rampStep,
                        const char* label)
{
    rig.run(changes);
    checkBlock(rig, sortedCopy(changes), beforeA, beforeB, rampStep, label);
}

// Steps on both parameters, the first at offset 0, land at their own samples,
// the host's values follow the block's end, and the next block holds them.
inline void stepsLandAtTheirOffsets(HostedPlugin& plugin, int rampStep)
{
    auto rig = Rig(plugin);

    if (!rig.ready())
        return;

    auto changes = ParameterChanges();
    changes.add(ParameterChange {.index = rig.a, .sampleOffset = 10, .value = 0.75f});
    changes.add(ParameterChange {.index = rig.b, .sampleOffset = 0, .value = 0.5f});
    changes.add(ParameterChange {.index = rig.b,
                 .sampleOffset = 40,
                 .value = 0.25f,
                 .previousValue = 0.5f});
    changes.add(ParameterChange {.index = rig.a,
                 .sampleOffset = 100,
                 .value = 0.125f,
                 .previousValue = 0.75f});

    runAndCheck(rig, changes, 0.f, 0.f, rampStep, "steps");

    check(std::abs(plugin.parameters()[rig.a].getNormalized() - 0.125f) < 1e-4f);
    check(std::abs(plugin.parameters()[rig.b].getNormalized() - 0.25f) < 1e-4f);

    runAndCheck(rig, {}, 0.125f, 0.25f, rampStep, "held after steps");
    check(plugin.takeDroppedParameterChanges() == 0);
}

// A ramp from 0.2 to 1 over samples 16 to 80, and one on B that runs past the
// block's end, after a block that set their start values.
inline void rampsFollowTheirLine(HostedPlugin& plugin, int rampStep)
{
    auto rig = Rig(plugin);

    if (!rig.ready())
        return;

    auto start = ParameterChanges();
    start.add(ParameterChange {.index = rig.a, .sampleOffset = 0, .value = 0.2f});
    start.add(ParameterChange {.index = rig.b, .sampleOffset = 0, .value = 0.6f});
    runAndCheck(rig, start, 0.f, 0.f, rampStep, "ramp start values");

    auto changes = ParameterChanges();
    changes.add(ParameterChange {.index = rig.a,
                 .sampleOffset = 16,
                 .value = 1.f,
                 .rampSamples = 64,
                 .previousValue = 0.2f});
    changes.add(ParameterChange {.index = rig.b,
                 .sampleOffset = 64,
                 .value = 0.f,
                 .rampSamples = 128,
                 .previousValue = 0.6f});

    runAndCheck(rig, changes, 0.2f, 0.6f, rampStep, "ramps");

    // B stopped where the block ended, half way down its line.
    check(std::abs(plugin.parameters()[rig.a].getNormalized() - 1.f) < 1e-4f);
    check(std::abs(plugin.parameters()[rig.b].getNormalized()
                   - changes[1].valueAt(blockSize - 1))
          < 1e-4f);
    check(plugin.takeDroppedParameterChanges() == 0);
}

// A ramp that a step on the same parameter cuts short: the line up to the
// sample before it, then the step, never the rest of the line.
inline void aStepCutsARampShort(HostedPlugin& plugin, int rampStep)
{
    auto rig = Rig(plugin);

    if (!rig.ready())
        return;

    auto ramp = ParameterChange {
        .index = rig.a, .sampleOffset = 0, .value = 1.f, .rampSamples = 100};

    auto changes = ParameterChanges();
    changes.add(ramp);
    changes.add(ParameterChange {.index = rig.a,
                 .sampleOffset = 50,
                 .value = 0.1f,
                 .previousValue = ramp.valueAt(49)});

    runAndCheck(rig, changes, 0.f, 0.f, rampStep, "a step cuts a ramp short");
    check(std::abs(plugin.parameters()[rig.a].getNormalized() - 0.1f) < 1e-4f);

    runAndCheck(rig, {}, 0.1f, 0.f, rampStep, "held after a cut ramp");
    check(plugin.takeDroppedParameterChanges() == 0);
}

// The audio thread's own value and automation in one block: the value is the
// block's start, the automation lands at its offsets after it.
inline void audioThreadValuesComeFirst(HostedPlugin& plugin, int rampStep)
{
    auto rig = Rig(plugin);

    if (!rig.ready())
        return;

    check(plugin.setParameterFromAudioThread(rig.a, 0.3f));
    check(plugin.setParameterFromAudioThread(rig.b, 0.9f));

    auto changes = ParameterChanges();
    changes.add(ParameterChange {.index = rig.a,
                 .sampleOffset = 20,
                 .value = 0.7f,
                 .previousValue = 0.3f});

    runAndCheck(rig, changes, 0.3f, 0.9f, rampStep, "audio thread then automation");
    check(plugin.takeDroppedParameterChanges() == 0);
}

} // namespace HostedAutomationChecks
