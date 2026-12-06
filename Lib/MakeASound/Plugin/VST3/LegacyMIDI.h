#pragma once

#include "VST3Common.h"
#include "../../MIDI/MIDI.h"
#include "../../MIDI/MidiValues.h"

#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

#include <algorithm>
#include <optional>

namespace MakeASound::VST3
{

// A controller, channel pressure, bend or program change as VST3 carries it: a
// LegacyMIDICCOutEvent in 7-bit values. nullopt for any other controller number.
inline std::optional<MIDI::Event> fromLegacyCC(const Vst::LegacyMIDICCOutEvent& cc,
                                               int offset) noexcept
{
    auto channel = static_cast<int>(cc.channel);

    if (cc.controlNumber < 128)
        return MIDI::Event::controlChange(
            channel, cc.controlNumber, MIDI::clampedFrom7Bit(cc.value), offset);

    switch (cc.controlNumber)
    {
        case Vst::kAfterTouch:
            return MIDI::Event::channelAftertouch(
                channel, MIDI::clampedFrom7Bit(cc.value), offset);

        case Vst::kPitchBend:
            return MIDI::Event::pitchBend(
                channel, MIDI::bendFromBytes(cc.value, cc.value2), offset);

        case Vst::kCtrlProgramChange:
            return MIDI::Event::programChange(
                channel, std::clamp(static_cast<int>(cc.value), 0, 127), offset);

        default:
            return std::nullopt;
    }
}

} // namespace MakeASound::VST3
