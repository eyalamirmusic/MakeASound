#pragma once

// Programs of a hosted plugin, over any HostedPlugin: the cases the hosted VST3,
// CLAP and AU suites run over HostFixturePrograms (three programs, Unity, Half
// and Quiet, setting its Gain to 1, 0.5 and 0.25) and over a fixture with none.

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <string>
#include <string_view>

namespace HostedProgramsChecks
{
using namespace MakeASound;
using namespace MakeASound::Hosting;
using nano::check;

inline int indexNamed(const Plugin& plugin, std::string_view name)
{
    const auto& list = plugin.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].name() == name)
            return i;

    return -1;
}

// Counts what the hosted plugin tells its host.
struct ValuesListener : HostEditListener
{
    void beginParameterEdit(int) noexcept override {}
    void performParameterEdit(int, float) noexcept override {}
    void endParameterEdit(int) noexcept override {}
    void parameterValuesChanged() noexcept override { ++valuesChanged; }

    int valuesChanged = 0;
};

inline bool near(float a, float b)
{
    return std::abs(a - b) < 1.0e-4f;
}

// One block of 1.0 in at 48 kHz: what comes out of the first output channel's
// first sample, the input scaled by the fixture's Gain.
inline float processedGain(HostedPlugin& plugin)
{
    constexpr auto numSamples = 64;
    const auto layout = plugin.getBusLayout();
    auto context = ProcessContext();
    context.prepare(layout);

    for (auto i = 0; i < layout.inputs.size(); ++i)
    {
        context.inputs[i].setSize(layout.inputs[i].numChannels, numSamples);
        context.inputs[i].fill(1.f);
    }

    for (auto i = 0; i < layout.outputs.size(); ++i)
    {
        context.outputs[i].setSize(layout.outputs[i].numChannels, numSamples);
        context.outputs[i].clear();
    }

    plugin.prepare(
        {.sampleRate = 48000, .maxBlockSize = numSamples, .layout = layout});

    // A second block, so an edit queued for the processor has landed too.
    plugin.process(context);
    plugin.process(context);
    plugin.release();

    check(!context.outputs.empty() && context.outputs[0].getNumChannels() > 0);

    if (context.outputs.empty() || context.outputs[0].getNumChannels() == 0)
        return -1.f;

    return context.outputs[0].getChannelPointer(0)[numSamples - 1];
}

// The three programs by name, Unity current; each selected becomes current and
// sets Gain, which the host re-reads and is told of and the processor applies;
// an index out of range changes nothing.
inline void programsAreSelectable(HostedPlugin& plugin)
{
    auto listener = ValuesListener();
    plugin.setHostEditListener(&listener);

    const auto gain = indexNamed(plugin, "Gain");
    check(gain >= 0);
    check(plugin.numPrograms() == 3);
    check(plugin.programName(0) == "Unity");
    check(plugin.programName(1) == "Half");
    check(plugin.programName(2) == "Quiet");
    check(plugin.programName(3).empty());
    check(plugin.programName(-1).empty());
    check(plugin.currentProgram() == 0);

    if (gain < 0 || plugin.numPrograms() != 3)
    {
        plugin.setHostEditListener(nullptr);
        return;
    }

    const auto gainOf = [&] { return plugin.parameters()[gain].getNormalized(); };
    check(near(gainOf(), 1.f));

    plugin.setCurrentProgram(2);
    check(plugin.currentProgram() == 2);
    check(near(gainOf(), 0.25f));
    check(listener.valuesChanged > 0);

    plugin.setCurrentProgram(1);
    check(plugin.currentProgram() == 1);
    check(near(gainOf(), 0.5f));
    check(near(processedGain(plugin), 0.5f));

    // Out of range: nothing moves.
    plugin.setCurrentProgram(3);
    plugin.setCurrentProgram(-1);
    check(plugin.currentProgram() == 1);
    check(near(gainOf(), 0.5f));

    // Selecting the current one again loads it again.
    plugin.parameters()[gain].setNormalized(0.75f);
    plugin.setCurrentProgram(1);
    check(near(gainOf(), 0.5f));

    plugin.setHostEditListener(nullptr);
}

// A plugin with no programs answers none and ignores a selection.
inline void noProgramsAreNone(HostedPlugin& plugin)
{
    check(plugin.numPrograms() == 0);
    check(plugin.currentProgram() == -1);
    check(plugin.programName(0).empty());
    plugin.setCurrentProgram(0);
    check(plugin.currentProgram() == -1);
}

} // namespace HostedProgramsChecks
