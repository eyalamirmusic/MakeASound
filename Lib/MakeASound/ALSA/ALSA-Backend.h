#pragma once

#include <alsa/asoundlib.h>
#include "../Common/Common.h"
#include "../MIDI/MidiInfo.h"
#include "../MIDI/MidiPortRegistry.h"
#include "../Devices/DeviceInfo.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace MakeASound::ALSA
{

enum class Direction
{
    Input,
    Output
};

struct Address
{
    int client {-1};
    int port {-1};

    bool isValid() const noexcept { return client >= 0 && port >= 0; }
    bool operator==(const Address&) const = default;
};

// Our own plumbing ports, hidden from enumeration. Virtual ports are not in here.
struct PortFilter
{
    int client {-1};
    int inputPort {-1};
    int outputPort {-1};

    bool shouldSkip(const Address& address) const noexcept;
};

// alsa-lib answers with a negative errno throughout.
Error getError(int result);

// Falls back to now for an event without a realtime stamp.
MidiTimePoint toTimePoint(const snd_seq_event_t& event, MidiTimePoint queueEpoch);

// "<client name>:<port name> <client>:<port>"
std::string getPortName(snd_seq_client_info_t* client, snd_seq_port_info_t* port);

std::string getPortIdentity(const Address& address);

// `addresses` comes back parallel to the result.
Vector<MidiPortInfo> getPorts(snd_seq_t* seq,
                              Direction direction,
                              const PortFilter& filter,
                              MidiPortRegistry& registry,
                              Vector<Address>& addresses);

constexpr auto maxShortMessageBytes = 12;

constexpr auto maxSysExChunkBytes = 512;

// Empty for an event carrying no MIDI. May point into `buffer`.
Span<const std::uint8_t> getEventBytes(snd_midi_event_t* coder,
                                       const snd_seq_event_t& event,
                                       Span<std::uint8_t> buffer);

// Returns the bytes taken, 0 when nothing complete is left. A SysEx event points
// into `message`, which must outlive the send.
int buildEvent(snd_midi_event_t* coder,
               Span<const std::uint8_t> message,
               int offset,
               snd_seq_event_t& event);

bool isPortAdded(const snd_seq_event_t& event);
bool isPortRemoved(const snd_seq_event_t& event);

} // namespace MakeASound::ALSA
