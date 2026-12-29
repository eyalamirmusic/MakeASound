#pragma once

#include "../Common/Common.h"
#include "MIDI.h"
#include <Miro/Miro.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace MakeASound
{

using MidiTimePoint = std::chrono::steady_clock::time_point;

struct MidiPortInfo
{
    bool operator==(const MidiPortInfo&) const = default;

    int id {};
    std::string name;

    MIRO_REFLECT(id, name)
};

struct MidiMessage
{
    // Seconds since the MidiManager was created, from the packet's hardware stamp.
    double timestamp {};

    // Framing bytes included. Refilled by the next message: copy what you keep.
    std::vector<std::uint8_t> bytes;

    MIRO_REFLECT(timestamp, bytes)
};

struct MidiInputEvent
{
    int portId {};
    MIDI::Event event;

    // On MidiManager::now()'s clock.
    MidiTimePoint arrival {};
};

class MidiEvents
{
public:
    static constexpr int defaultCapacity = 1024;

    MidiEvents() { events.reserve(defaultCapacity); }
    explicit MidiEvents(int capacity) { events.reserve(capacity); }

    void clear() noexcept { events.clear(); }
    bool empty() const noexcept { return events.empty(); }
    int size() const noexcept { return events.size(); }

    auto begin() noexcept { return events.begin(); }
    auto end() noexcept { return events.end(); }
    auto begin() const noexcept { return events.begin(); }
    auto end() const noexcept { return events.end(); }

    MidiInputEvent& operator[](int i) { return events[i]; }
    const MidiInputEvent& operator[](int i) const { return events[i]; }

    Vector<MidiInputEvent>& raw() noexcept { return events; }
    const Vector<MidiInputEvent>& raw() const noexcept { return events; }

private:
    Vector<MidiInputEvent> events;
};

// Informational only.
enum class MidiNotification
{
    PortAdded,
    PortRemoved,
    SysExDropped,
    QueueOverflow
};

using MidiInputCallback = std::function<void(const MidiMessage&)>;
using MidiNotificationCallback = std::function<void(MidiNotification)>;

// The channel is rendered 1-based.
std::string formatMessage(const MidiMessage& message);

} // namespace MakeASound
