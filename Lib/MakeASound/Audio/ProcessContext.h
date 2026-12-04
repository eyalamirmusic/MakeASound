#pragma once

#include "Buffer.h"
#include "BusLayout.h"
#include "ParameterChanges.h"
#include "Playhead.h"
#include "../MIDI/MIDI.h"

namespace MakeASound
{

// The nearest whole rate, halves away from zero (std::lround), for code that
// genuinely needs an integer: a table sized per second, a rate used as a key or
// printed as "48000 Hz". Never feed it back into time-to-sample maths.
int roundSampleRate(double sampleRate) noexcept;

// What a Processor is prepared for. The rate is exactly what the host said: every
// plugin format passes a double (VST3, AU, AUv3; AAX a float), and video pull-up
// and pull-down rates such as 44055.94 are not whole. Device I/O stays integral,
// since hardware clocks are (DeviceInfo, StreamConfig, AudioCallbackInfo); the
// Engine converts at its boundary, exactly.
struct ProcessSpec
{
    bool operator==(const ProcessSpec&) const = default;

    int roundedSampleRate() const noexcept { return roundSampleRate(sampleRate); }

    double sampleRate = 0.0;
    int maxBlockSize = 0;
    BusLayout layout;

    // The processor is prepared to render faster or slower than real time (a
    // bounce, an export). A hosted plugin is told at prepare(): a VST3 through
    // ProcessSetup::processMode (and every block's ProcessData) as kOffline, an
    // Audio Unit through kAudioUnitProperty_OfflineRender before it is
    // initialized, a CLAP plugin through clap.render before it is activated. A
    // host that switches in or out of offline rendering prepares again. Our
    // own plugins see it here and per block, as ProcessContext::isOffline; a
    // host that switches while they are prepared has their adapter prepare
    // them again with the new value, as JUCE's wrappers do.
    bool isOffline = false;
};

// One block's worth of buses. The audio buffers refer to memory the host owns
// (a device callback's scratch, a plugin host's channel arrays); the MIDI buffers,
// paramChanges and the vectors are reserved by prepare() and never grow after it.
//
// The main*() accessors hand back bus 0, or a stand-in for a bus the layout did
// not declare: an empty Buffer for audio, a real MIDI::Buffer that reads empty and
// swallows writes for MIDI. So code written against mainOutput() runs unchanged
// under a layout with no output, and reaching an undeclared bus is an empty
// block rather than an out-of-bounds read.
struct ProcessContext
{
    static constexpr int defaultMidiCapacity = 1024;
    static constexpr int defaultParameterChangeCapacity = 1024;

    // Bytes of SysEx past SysEx::inlineBytes that each declared MIDI bus holds per
    // block (MIDI::Buffer's arena), as much as a device port assembles.
    static constexpr int defaultSysExCapacity = 64 * 1024;

    // Host thread. Sizes the bus vectors to the layout and reserves every MIDI
    // buffer, the stand-ins included, and paramChanges. Only the declared buses
    // get a SysEx arena: the stand-ins have none, so they drop a long SysEx.
    void prepare(const BusLayout& layout,
                 int midiCapacity = defaultMidiCapacity,
                 int parameterChangeCapacity = defaultParameterChangeCapacity,
                 int sysExCapacity = defaultSysExCapacity);

    // Every MIDI buffer, in and out, stand-ins included.
    void clearMidi() noexcept;

    // The output half of clearMidi(), stand-in included.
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

    // The block's host automation, sorted by offset. A plugin that reads only
    // its parameters' values already sees each at the block's end.
    ParameterChanges paramChanges;

    // The host renders this block faster or slower than real time (a bounce,
    // an export), so the plugin may trade speed for quality and must not count
    // on the wall clock. The VST3 adapter reads each block's
    // ProcessData::processMode == kOffline, the AU kAudioUnitProperty_OfflineRender, the AUv3
    // renderingOffline, and AAX its Entering/ExitingOfflineMode notifications;
    // a device stream and the standalone are always real time.
    bool isOffline = false;

private:
    Buffer detachedInput;
    Buffer detachedOutput;
    MIDI::Buffer detachedMidiIn;
    MIDI::Buffer detachedMidiOut;
};

} // namespace MakeASound
