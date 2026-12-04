#pragma once

#include "AUCommon.h"
#include "../../Audio/Playhead.h"
#include "../../MIDI/MIDI.h"

#include <CoreMIDI/CoreMIDI.h>

#include <optional>

namespace MakeASound::AU
{

// What the host's callbacks say; the sample time is the transport's timeline
// position, or the timestamp's stream clock when the host has no transport.
// isValid when any callback answered. `callbacks` is the unit's own
// HostCallbackInfo: its transportStateProc2, which AUBase has no CallHost for,
// is preferred, since only it says whether the host is recording.
Playhead readPlayhead(const au::AUBase& unit,
                      const HostCallbackInfo& callbacks,
                      const AudioTimeStamp& timestamp) noexcept;

// A channel message as AUMIDIBase hands it over (the status's high nibble, the
// channel apart), at `frame`, through MIDI::convertMidi; data bytes past 127 are
// clamped. Nullopt for what does not map.
std::optional<MIDI::Event> channelEvent(
    UInt8 status, UInt8 channel, UInt8 data1, UInt8 data2, UInt32 frame) noexcept;

// A whole F0..F7 message of any length; past MIDI::SysEx::inlineBytes it refers
// to `data` (Event::sysExReferring), so add it to a Buffer before `data` goes.
std::optional<MIDI::Event> sysExEvent(const UInt8* data, UInt32 length) noexcept;

// Appends the event as one packet stamped with its sample offset. Null when the
// list is full, as MIDIPacketListAdd answers; an event with no bytes adds nothing.
MIDIPacket* addPacket(MIDIPacketList& list,
                      ByteCount capacity,
                      MIDIPacket* current,
                      const MIDI::Event& event) noexcept;

} // namespace MakeASound::AU
