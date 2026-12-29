#include "ProcessContext.h"

#include <cmath>

namespace MakeASound
{

int roundSampleRate(double sampleRate) noexcept
{
    return static_cast<int>(std::lround(sampleRate));
}

void ProcessContext::prepare(const BusLayout& layout,
                             int midiCapacity,
                             int parameterChangeCapacity,
                             int sysExCapacity)
{
    paramChanges.reserveAtLeast(parameterChangeCapacity);
    paramChanges.clear();

    inputs.resize(layout.inputs.size());
    outputs.resize(layout.outputs.size());
    midiIn.resize(layout.midiInputs.size());
    midiOut.resize(layout.midiOutputs.size());

    for (auto& buffer: midiIn)
    {
        buffer.reserveAtLeast(midiCapacity);
        buffer.reserveSysEx(sysExCapacity);
    }

    for (auto& buffer: midiOut)
    {
        buffer.reserveAtLeast(midiCapacity);
        buffer.reserveSysEx(sysExCapacity);
    }

    detachedMidiIn.reserveAtLeast(midiCapacity);
    detachedMidiOut.reserveAtLeast(midiCapacity);
    clearMidi();
}

void ProcessContext::clearMidi() noexcept
{
    for (auto& buffer: midiIn)
        buffer.clear();

    detachedMidiIn.clear();
    clearMidiOut();
}

void ProcessContext::clearMidiOut() noexcept
{
    for (auto& buffer: midiOut)
        buffer.clear();

    detachedMidiOut.clear();
}

} // namespace MakeASound
