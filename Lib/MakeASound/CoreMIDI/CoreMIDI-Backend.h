#pragma once

#include <CoreMIDI/CoreMIDI.h>
#include "../Common/Common.h"
#include "../MIDI/MidiInfo.h"
#include "../MIDI/MidiParser.h"
#include "../MIDI/MidiPortRegistry.h"
#include "../Devices/DeviceInfo.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace MakeASound::CoreMIDI
{

enum class Direction
{
    Input,
    Output
};

Error getError(OSStatus status);

// Make one per packet list: the offset drifts across sleep (see README.md).
struct ClockAnchor
{
    ClockAnchor();

    // A stamp of 0 converts to now.
    MidiTimePoint toTimePoint(MIDITimeStamp stamp) const;

    MidiTimePoint steady {};
    std::uint64_t mach {};
};

MidiTimePoint toTimePoint(MIDITimeStamp stamp);

std::string getPortName(MIDIEndpointRef endpoint);
std::string getPortIdentity(MIDIEndpointRef endpoint);

int getPortCount(Direction direction);
MIDIEndpointRef getEndpoint(Direction direction, int portNumber);

Vector<MidiPortInfo> getPorts(Direction direction, MidiPortRegistry& registry);

// Allocation-free; safe on Core MIDI's receive thread.
using PacketSink = MidiSink<Span<const std::uint8_t>, MidiTimePoint>;
void forEachPacket(const MIDIPacketList* list, const PacketSink& sink);

// Stack storage for one list, for sends from an audio callback.
struct PacketListBuffer
{
    static constexpr int bytes = 4096;

    MIDIPacketList* get() noexcept
    {
        return reinterpret_cast<MIDIPacketList*>(storage);
    }

    alignas(8) std::uint8_t storage[bytes];
};

// How many of `bytes` fit in the list; call again for the rest. 0: none fit.
int buildPacketList(PacketListBuffer& buffer,
                    const std::uint8_t* bytes,
                    int size,
                    MIDITimeStamp timestamp);

} // namespace MakeASound::CoreMIDI
