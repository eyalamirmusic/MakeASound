#pragma once

// A hosted plugin's audio-thread paths under the allocation ban, over any
// HostedPlugin, VST3 or Audio Unit: what HostingAllocationTests.cpp and
// HostingAUAllocationTests.cpp measure over the fixtures and the test module's
// units, and what makeasound_add_allocation_tests measures over a consumer's
// own bundle and units (PluginAllocations/HostedVST3.cpp, HostedAU.cpp). The
// host side is measured together with the plugin it hosts.

#include "AllocationProbe.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <algorithm>
#include <array>
#include <cstdint>

namespace HostingAllocation
{
using Probe::allocationsIn;

// A context sized for the plugin's layout, and the plugin prepared for it at
// 48 kHz.
inline MakeASound::ProcessContext
    contextFor(MakeASound::Hosting::HostedPlugin& plugin, int blockSize)
{
    auto context = MakeASound::ProcessContext();
    const auto layout = plugin.getBusLayout();
    context.prepare(layout);

    for (auto i = 0; i < layout.inputs.size(); ++i)
        context.inputs[i].setSize(layout.inputs[i].numChannels, blockSize);

    for (auto i = 0; i < layout.outputs.size(); ++i)
        context.outputs[i].setSize(layout.outputs[i].numChannels, blockSize);

    plugin.prepare(
        {.sampleRate = 48000, .maxBlockSize = blockSize, .layout = layout});
    return context;
}

// The plugin's first blocks, unmeasured: they may settle anything lazy of its
// own.
inline void warmUp(MakeASound::Hosting::HostedPlugin& plugin,
                   MakeASound::ProcessContext& context)
{
    for (auto i = 0; i < 4; ++i)
        plugin.process(context);
}

// Thirty-two measured blocks, each after `eachBlock(block)` fills what the host
// hands it, inside the measurement.
template <typename EachBlock>
int allocationsOverBlocks(MakeASound::Hosting::HostedPlugin& plugin,
                          MakeASound::ProcessContext& context,
                          EachBlock&& eachBlock)
{
    return allocationsIn(
        [&]
        {
            for (auto block = 0; block < 32; ++block)
            {
                eachBlock(block);
                plugin.process(context);
            }
        });
}

// A block's automation for the first `numParams` parameters, as many as the
// context's paramChanges holds: per parameter a step at the block's start, one
// a quarter in and a ramp from half way that runs past the block's end, each
// with its previous value, sorted as a host hands it over.
inline void fillAutomation(MakeASound::ProcessContext& context,
                           int numParams,
                           int block,
                           int blockSize)
{
    using MakeASound::ParameterChange;

    constexpr auto perParameter = 3;
    auto& changes = context.paramChanges;
    changes.clear();

    auto count = std::min(numParams, changes.capacity() / perParameter);

    for (auto i = 0; i < count; ++i)
    {
        auto low = static_cast<float>((block + i) % 8) / 8.f;
        auto high = 1.f - low;

        changes.add(ParameterChange {
            .index = i, .sampleOffset = 0, .value = low, .previousValue = high});
        changes.add(ParameterChange {.index = i,
                                     .sampleOffset = blockSize / 4,
                                     .value = high,
                                     .previousValue = low});
        changes.add(ParameterChange {.index = i,
                                     .sampleOffset = blockSize / 2,
                                     .value = low,
                                     .rampSamples = blockSize,
                                     .previousValue = high});
    }

    changes.sortByOffset();
}

// Host automation into the plugin in every measured block: steps and ramps on
// as many parameters as a full paramChanges holds, beside audio-thread writes to
// the first two, so each format's conversion (VST3 queue points, Audio Unit
// scheduled events, CLAP value events) runs at its fullest.
inline int automationBlocksAllocations(MakeASound::Hosting::HostedPlugin& plugin,
                                       int blockSize)
{
    auto context = contextFor(plugin, blockSize);
    warmUp(plugin, context);

    auto numParams = plugin.parameters().size();
    auto written = std::min(2, numParams);

    auto count = allocationsOverBlocks(
        plugin,
        context,
        [&](int block)
        {
            for (auto i = 0; i < written; ++i)
                plugin.setParameterFromAudioThread(i, (block % 8) / 8.f);

            fillAutomation(context, numParams, block, blockSize);
        });

    context.paramChanges.clear();
    return count;
}

// Everything a busy host block carries, for any plugin: a playing fallback
// playhead, edits to every parameter queued from the message thread and drained
// inside the measured blocks, audio-thread writes to the first two parameters,
// automation on every parameter (fillAutomation), and where the plugin takes
// MIDI a note on, a controller and a note off.
inline int busyBlocksAllocations(MakeASound::Hosting::HostedPlugin& plugin,
                                 int blockSize)
{
    auto context = contextFor(plugin, blockSize);
    auto playing = MakeASound::Playhead();
    playing.isPlaying = true;
    plugin.setFallbackPlayhead(playing);

    warmUp(plugin, context);

    auto& params = plugin.parameters();

    for (auto i = 0; i < params.size(); ++i)
        params[i].setValue(0.25f);

    auto written = std::min(2, params.size());
    auto takesMidi = !context.midiIn.empty();

    return allocationsOverBlocks(
        plugin,
        context,
        [&](int block)
        {
            for (auto i = 0; i < written; ++i)
                plugin.setParameterFromAudioThread(i, (block % 8) / 8.f);

            fillAutomation(context, params.size(), block, blockSize);

            if (takesMidi)
            {
                auto pitch = 60 + block % 12;
                context.clearMidi();
                context.midiIn[0].add(
                    MakeASound::MIDI::Event::noteOn(0, pitch, 0.7f, 3));
                context.midiIn[0].add(
                    MakeASound::MIDI::Event::controlChange(0, 1, 0.5f, 5));
                context.midiIn[0].add(
                    MakeASound::MIDI::Event::noteOff(0, pitch, 0.f, 9));
            }
        });
}

// SysEx past MIDI::SysEx::inlineBytes into a plugin that takes MIDI: each block
// a short message and a dump of `dumpBytes`, copied into the input bus's arena
// inside the measurement, then converted for the plugin and, where it echoes,
// back into the output bus's arena. `echoed` is the last block's MIDI out count.
inline int longSysExBlocksAllocations(MakeASound::Hosting::HostedPlugin& plugin,
                                      int blockSize,
                                      int dumpBytes,
                                      int& echoed)
{
    auto context = contextFor(plugin, blockSize);
    warmUp(plugin, context);
    echoed = 0;

    if (context.midiIn.empty())
        return 0;

    // Built outside the measurement: the ban counts frees too.
    auto dump = MakeASound::Vector<std::uint8_t>(dumpBytes);
    std::fill(dump.begin(), dump.end(), std::uint8_t {0x33});
    dump.front() = 0xf0;
    dump.back() = 0xf7;

    const auto shortOne =
        std::array<std::uint8_t, 6> {0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7};

    auto count = allocationsOverBlocks(
        plugin,
        context,
        [&](int block)
        {
            dump[1] = static_cast<std::uint8_t>(block & 0x7f);
            context.clearMidi();
            context.midiIn[0].addSysEx(shortOne.data(), 6, 2);
            context.midiIn[0].addSysEx(dump.data(), dumpBytes, 4);
        });

    echoed = context.midiOut.empty() ? 0 : context.midiOut[0].size();
    return count;
}

// After release() and a second prepare(), the room the first one reserved
// (automation, the SysEx arenas, the event lists) still holds a busy block:
// automation on every parameter, audio-thread writes to the first two, a long
// dump where the plugin takes MIDI, and reset() on the audio thread every eighth
// block, which is the audio thread's too.
inline int lifecycleBlocksAllocations(MakeASound::Hosting::HostedPlugin& plugin,
                                      int blockSize)
{
    auto context = contextFor(plugin, blockSize);
    warmUp(plugin, context);

    plugin.release();
    plugin.prepare({.sampleRate = 48000,
                    .maxBlockSize = blockSize,
                    .layout = plugin.getBusLayout()});
    warmUp(plugin, context);

    constexpr auto dumpBytes = 4000;
    auto dump = MakeASound::Vector<std::uint8_t>(dumpBytes);
    std::fill(dump.begin(), dump.end(), std::uint8_t {0x22});
    dump.front() = 0xf0;
    dump.back() = 0xf7;

    auto numParams = plugin.parameters().size();
    auto written = std::min(2, numParams);

    auto count = allocationsOverBlocks(
        plugin,
        context,
        [&](int block)
        {
            if (block % 8 == 7)
                plugin.reset();

            for (auto i = 0; i < written; ++i)
                plugin.setParameterFromAudioThread(i, (block % 8) / 8.f);

            fillAutomation(context, numParams, block, blockSize);
            context.clearMidi();

            if (!context.midiIn.empty())
                context.midiIn[0].addSysEx(dump.data(), dumpBytes, 4);
        });

    context.paramChanges.clear();
    return count;
}

} // namespace HostingAllocation
