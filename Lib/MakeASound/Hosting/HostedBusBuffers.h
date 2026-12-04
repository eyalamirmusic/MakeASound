#pragma once

// Internal to the hosted formats.

#include "../Audio/ProcessContext.h"

#include <vector>

namespace MakeASound::Hosting
{

// The samples in a block: its first output's, else its first input's.
int blockLengthOf(const ProcessContext& context) noexcept;

// The caller's buffer for `bus`, or null when it supplied none or an empty one.
Buffer* suppliedBus(Vector<Buffer>& buffers, int bus) noexcept;
const Buffer* suppliedBus(const Vector<Buffer>& buffers, int bus) noexcept;

// The channel tables a plugin's audio buses are handed: sized in prepare() and
// only re-pointed per block. A channel the caller did not supply reads silence
// or writes scratch, since a plugin may touch every channel of every bus it
// declares.
class HostedBusBuffers
{
public:
    // Message thread: a table per bus of `layout`, a pointer per channel, and
    // the stand-ins maxBlockSize long.
    void prepare(const BusLayout& layout, int maxBlockSize);

    // Audio thread, allocation-free: every table pointed at the context's
    // buffers, for a block of at most maxBlockSize.
    void bind(ProcessContext& context, int numSamples) noexcept;

    int numInputs() const noexcept { return static_cast<int>(inputs.size()); }
    int numOutputs() const noexcept { return static_cast<int>(outputs.size()); }

    float** inputChannels(int bus) noexcept { return inputs[index(bus)].data(); }
    float** outputChannels(int bus) noexcept { return outputs[index(bus)].data(); }

    int numInputChannels(int bus) const noexcept
    {
        return static_cast<int>(inputs[index(bus)].size());
    }

    int numOutputChannels(int bus) const noexcept
    {
        return static_cast<int>(outputs[index(bus)].size());
    }

    // Whether the last bind() found the caller's buffer for input `bus`.
    bool inputSupplied(int bus) const noexcept { return supplied[index(bus)] != 0; }

private:
    static size_t index(int bus) noexcept { return static_cast<size_t>(bus); }

    std::vector<std::vector<float*>> inputs;
    std::vector<std::vector<float*>> outputs;
    std::vector<char> supplied;
    std::vector<float> silence;
    std::vector<float> scratch;
};

} // namespace MakeASound::Hosting
