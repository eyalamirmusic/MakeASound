#pragma once

#include "Buffer.h"
#include "BusLayout.h"
#include "ParameterChanges.h"
#include "Playhead.h"
#include "../MIDI/MIDI.h"

namespace MakeASound
{

// std::lround. Never feed the result back into time-to-sample maths.
int roundSampleRate(double sampleRate) noexcept;

// `sampleRate` is exactly what the host said, and need not be whole.
struct ProcessSpec
{
    bool operator==(const ProcessSpec&) const = default;

    int roundedSampleRate() const noexcept { return roundSampleRate(sampleRate); }

    double sampleRate = 0.0;
    int maxBlockSize = 0;
    BusLayout layout;

    // Rendering faster or slower than real time; a switch prepares again.
    bool isOffline = false;
};

// main*() return bus 0, or an empty stand-in for a bus the layout did not declare.
struct ProcessContext
{
    static constexpr int defaultMidiCapacity = 1024;
    static constexpr int defaultParameterChangeCapacity = 1024;

    // Bytes per declared MIDI bus per block, past SysEx::inlineBytes.
    static constexpr int defaultSysExCapacity = 64 * 1024;

    // Host thread. The stand-ins get no SysEx arena, so they drop a long SysEx.
    void prepare(const BusLayout& layout,
                 int midiCapacity = defaultMidiCapacity,
                 int parameterChangeCapacity = defaultParameterChangeCapacity,
                 int sysExCapacity = defaultSysExCapacity);

    // In and out, stand-ins included.
    void clearMidi() noexcept;
    void clearMidiOut() noexcept;

    const Buffer& mainInput() const noexcept
    {
        return inputs.empty() ? detachedInput : inputs[0];
    }

    Buffer& mainOutput() noexcept
    {
        return outputs.empty() ? detachedOutput : outputs[0];
    }

    MIDI::Buffer& mainMidiIn() noexcept
    {
        return midiIn.empty() ? detachedMidiIn : midiIn[0];
    }

    MIDI::Buffer& mainMidiOut() noexcept
    {
        return midiOut.empty() ? detachedMidiOut : midiOut[0];
    }

    Vector<Buffer> inputs;
    Vector<Buffer> outputs;
    Vector<MIDI::Buffer> midiIn;
    Vector<MIDI::Buffer> midiOut;

    Playhead playhead;

    // Sorted by offset. Parameter values already hold the block's end.
    ParameterChanges paramChanges;

    // Faster or slower than real time: don't count on the wall clock.
    bool isOffline = false;

private:
    Buffer detachedInput;
    Buffer detachedOutput;
    MIDI::Buffer detachedMidiIn;
    MIDI::Buffer detachedMidiOut;
};

} // namespace MakeASound
