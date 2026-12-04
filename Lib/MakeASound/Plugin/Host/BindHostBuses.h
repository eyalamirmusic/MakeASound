#pragma once

#include "PluginWrapper.h"

#include <algorithm>

namespace MakeASound
{

// Binds a host's arrays of buses, as many as the layout has, each output
// pre-populated from the input at its index. `channelsOf(bus)` and
// `channelsTable(bus)` read one host bus. A null table, as null channel
// pointers (a JUCE host's inactive bus), is the wrapper's to fill with silent
// scratch of the bus's width.
template <typename HostBus, typename ChannelsOf, typename ChannelsTable>
void bindHostBuses(PluginWrapper& wrapper,
                   const HostBus* inputs,
                   int numInputs,
                   const HostBus* outputs,
                   int numOutputs,
                   int numSamples,
                   ChannelsOf&& channelsOf,
                   ChannelsTable&& channelsTable) noexcept
{
    const auto& layout = wrapper.busLayout();

    for (auto bus = 0; bus < std::min(layout.inputs.size(), numInputs); ++bus)
        wrapper.bindInput(
            bus, channelsTable(inputs[bus]), channelsOf(inputs[bus]), numSamples);

    for (auto bus = 0; bus < std::min(layout.outputs.size(), numOutputs); ++bus)
    {
        const float* const* matching = nullptr;
        auto matchingChannels = 0;

        if (bus < numInputs)
        {
            matching = channelsTable(inputs[bus]);
            matchingChannels = channelsOf(inputs[bus]);
        }

        wrapper.bindOutput(bus,
                           channelsTable(outputs[bus]),
                           channelsOf(outputs[bus]),
                           numSamples,
                           matching,
                           matchingChannels);
    }
}

} // namespace MakeASound
