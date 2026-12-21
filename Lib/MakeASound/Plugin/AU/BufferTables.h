#pragma once

#include "../Host/PluginWrapper.h"

#include <CoreAudioTypes/CoreAudioTypes.h>

#include <algorithm>

namespace MakeASound::AU
{

// How an input the host gave no buffers for is bound: every channel absent at
// the bus's width (silence), or with no channels at all.
enum class AbsentInput
{
    silentAtBusWidth,
    unbound
};

// The channel pointer tables an Audio Unit binds the plugin's buses through,
// AU v2's and AUv3's alike, sized to the layout before rendering. Audio thread
// after resize().
struct BufferTables
{
    void resize(const BusLayout& layout)
    {
        inputs.resize(layout.inputs.size());
        inputBound.resize(layout.inputs.size());
        outputs.resize(layout.outputs.size());

        for (auto bus = 0; bus < layout.inputs.size(); ++bus)
            inputs[bus].resize(layout.inputs[bus].numChannels);

        for (auto bus = 0; bus < layout.outputs.size(); ++bus)
            outputs[bus].resize(layout.outputs[bus].numChannels);
    }

    // The input's table pointed at the list's buffers and bound, as many
    // channels as both have.
    void bindInput(PluginWrapper& wrapper,
                   int bus,
                   const AudioBufferList& list,
                   int numSamples) noexcept
    {
        auto& table = inputs[bus];
        auto channels =
            std::min(table.size(), static_cast<int>(list.mNumberBuffers));

        for (auto ch = 0; ch < channels; ++ch)
            table[ch] = static_cast<const float*>(list.mBuffers[ch].mData);

        wrapper.bindInput(bus, table.data(), channels, numSamples);
        inputBound[bus] = channels == table.size() ? 1 : 0;
    }

    // A null list (no input pulled) binds as `absent` says.
    void bindPulledInput(PluginWrapper& wrapper,
                         int bus,
                         const AudioBufferList* list,
                         int numSamples,
                         AbsentInput absent) noexcept
    {
        inputBound[bus] = 0;

        if (list != nullptr)
        {
            bindInput(wrapper, bus, *list, numSamples);
            return;
        }

        if (absent == AbsentInput::unbound)
        {
            wrapper.bindInput(bus, nullptr, 0, numSamples);
            return;
        }

        auto& table = inputs[bus];
        std::fill(table.begin(), table.end(), nullptr);
        wrapper.bindInput(bus, table.data(), table.size(), numSamples);
    }

    // A null list binds every channel absent, so the plugin writes scratch of
    // the bus's width.
    void bindOutputFrom(PluginWrapper& wrapper,
                        int bus,
                        const AudioBufferList* list,
                        int numSamples) noexcept
    {
        auto& table = outputs[bus];

        if (list == nullptr)
        {
            std::fill(table.begin(), table.end(), nullptr);
            wrapper.bindOutput(bus, table.data(), table.size(), numSamples);
            return;
        }

        auto channels =
            std::min(table.size(), static_cast<int>(list->mNumberBuffers));

        for (auto ch = 0; ch < channels; ++ch)
            table[ch] = static_cast<float*>(list->mBuffers[ch].mData);

        bindOutput(wrapper, bus, channels, numSamples);
    }

    // The output's table, its first `channels` already pointed, bound over the
    // input at its index where that was bound whole at the same width.
    void bindOutput(PluginWrapper& wrapper,
                    int bus,
                    int channels,
                    int numSamples) noexcept
    {
        auto matching = static_cast<const float* const*>(nullptr);
        auto matchingChannels = 0;

        if (bus < inputs.size() && inputBound[bus] != 0
            && inputs[bus].size() == channels)
        {
            matching = inputs[bus].data();
            matchingChannels = channels;
        }

        wrapper.bindOutput(bus,
                           outputs[bus].data(),
                           channels,
                           numSamples,
                           matching,
                           matchingChannels);
    }

    Vector<Vector<const float*>> inputs;
    Vector<Vector<float*>> outputs;

    // Per input bus, whether this block bound every channel of it.
    Vector<char> inputBound;
};

} // namespace MakeASound::AU
