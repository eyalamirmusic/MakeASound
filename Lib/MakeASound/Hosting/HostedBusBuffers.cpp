#include "HostedBusBuffers.h"

#include <algorithm>

namespace MakeASound::Hosting
{

int blockLengthOf(const ProcessContext& context) noexcept
{
    if (!context.outputs.empty())
        return context.outputs[0].getNumSamples();

    if (!context.inputs.empty())
        return context.inputs[0].getNumSamples();

    return 0;
}

Buffer* suppliedBus(Vector<Buffer>& buffers, int bus) noexcept
{
    return bus >= 0 && bus < buffers.size() && !buffers[bus].isEmpty()
               ? &buffers[bus]
               : nullptr;
}

const Buffer* suppliedBus(const Vector<Buffer>& buffers, int bus) noexcept
{
    return bus >= 0 && bus < buffers.size() && !buffers[bus].isEmpty()
               ? &buffers[bus]
               : nullptr;
}

namespace
{
void sizeTables(std::vector<std::vector<float*>>& tables, const Vector<Bus>& buses)
{
    tables.resize(static_cast<size_t>(buses.size()));

    for (auto i = 0; i < buses.size(); ++i)
        tables[static_cast<size_t>(i)].assign(
            static_cast<size_t>(std::max(0, buses[i].numChannels)), nullptr);
}

void pointTable(std::vector<float*>& table,
                Buffer* supplied,
                float* standIn) noexcept
{
    for (auto ch = size_t {0}; ch < table.size(); ++ch)
    {
        auto channel = static_cast<int>(ch);
        table[ch] = supplied != nullptr && channel < supplied->getNumChannels()
                        ? supplied->getChannelPointer(channel)
                        : standIn;
    }
}
} // namespace

void HostedBusBuffers::prepare(const BusLayout& layout, int maxBlockSize)
{
    sizeTables(inputs, layout.inputs);
    sizeTables(outputs, layout.outputs);
    supplied.assign(inputs.size(), 0);

    auto length = static_cast<size_t>(std::max(0, maxBlockSize));
    silence.assign(length, 0.f);
    scratch.assign(length, 0.f);
}

void HostedBusBuffers::bind(ProcessContext& context, int numSamples) noexcept
{
    for (auto bus = 0; bus < numInputs(); ++bus)
    {
        auto* buffer = suppliedBus(context.inputs, bus);
        supplied[index(bus)] = buffer != nullptr ? 1 : 0;
        pointTable(inputs[index(bus)], buffer, silence.data());
    }

    for (auto bus = 0; bus < numOutputs(); ++bus)
        pointTable(
            outputs[index(bus)], suppliedBus(context.outputs, bus), scratch.data());

    // A silent input is still read by the plugin: it must hold zeros.
    std::fill(silence.begin(), silence.begin() + numSamples, 0.f);
}

} // namespace MakeASound::Hosting
