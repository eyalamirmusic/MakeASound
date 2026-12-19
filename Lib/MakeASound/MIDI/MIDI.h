#pragma once

#include "../Common/Common.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <variant>

namespace MakeASound::MIDI
{

struct NoteOn
{
    int pitch = 0; // 0..127
    float velocity = 0.f; // 0..1
};

struct NoteOff
{
    int pitch = 0;
    float velocity = 0.f;
};

struct ControlChange
{
    int controller = 0; // 0..127
    float value = 0.f; // 0..1
};

struct PitchBend
{
    float value = 0.f; // -1..+1
};

struct ChannelAftertouch
{
    float pressure = 0.f; // 0..1
};

struct PolyAftertouch
{
    int pitch = 0;
    float pressure = 0.f;
};

struct ProgramChange
{
    int program = 0; // 0..127
};

// A whole F0..F7 message. Read it through bytes(), never `data`: past inlineBytes,
// `data` holds the address of the bytes (see README.md).
struct SysEx
{
    static constexpr int inlineBytes = 32;

    // The most the device queues carry; a longer dump needs callback mode.
    static constexpr int maxBytes = inlineBytes;

    std::array<uint8_t, inlineBytes> data {};
    int size = 0;

    bool isInline() const noexcept { return size <= inlineBytes; }

    const uint8_t* bytes() const noexcept
    {
        if (isInline())
            return data.data();

        auto address = static_cast<const uint8_t*>(nullptr);
        std::memcpy(&address, data.data(), sizeof(address));
        return address;
    }

    const uint8_t* begin() const noexcept { return bytes(); }
    const uint8_t* end() const noexcept { return bytes() + size; }
};

static_assert(sizeof(const uint8_t*) <= SysEx::inlineBytes);

template <class... Ts>
struct overloaded : Ts...
{
    using Ts::operator()...;
};
template <class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

class Event
{
public:
    int sampleOffset = 0;

    // 0..15; -1 for SysEx and anything else without a channel.
    int channel = 0;

    static Event noteOn(int channel,
                        int pitch,
                        float velocity,
                        int sampleOffset = 0) noexcept;

    static Event noteOff(int channel,
                         int pitch,
                         float velocity,
                         int sampleOffset = 0) noexcept;

    static Event controlChange(int channel,
                               int controller,
                               float value,
                               int sampleOffset = 0) noexcept;

    static Event pitchBend(int channel, float value, int sampleOffset = 0) noexcept;

    static Event channelAftertouch(int channel,
                                   float pressure,
                                   int sampleOffset = 0) noexcept;

    static Event polyAftertouch(int channel,
                                int pitch,
                                float pressure,
                                int sampleOffset = 0) noexcept;

    static Event
        programChange(int channel, int program, int sampleOffset = 0) noexcept;

    // Up to SysEx::inlineBytes; empty (and asserts in debug) otherwise.
    static Event
        sysEx(const uint8_t* bytes, int size, int sampleOffset = 0) noexcept;

    // Any length. Past SysEx::inlineBytes, `bytes` must outlive the event.
    static Event sysExReferring(const uint8_t* bytes,
                                int size,
                                int sampleOffset = 0) noexcept;

    // nullopt when `bytes` is null or `size` is 0 or past INT_MAX.
    static std::optional<Event> checkedSysExReferring(const uint8_t* bytes,
                                                      std::uint32_t size,
                                                      int sampleOffset = 0) noexcept;

    bool isNoteOn() const noexcept;
    bool isNoteOff() const noexcept;
    bool isControlChange() const noexcept;
    bool isPitchBend() const noexcept;
    bool isChannelAftertouch() const noexcept;
    bool isPolyAftertouch() const noexcept;
    bool isProgramChange() const noexcept;
    bool isSysEx() const noexcept;

    // Null unless the event is of that kind (std::get_if semantics).
    const NoteOn* asNoteOn() const noexcept;
    const NoteOff* asNoteOff() const noexcept;
    const ControlChange* asControlChange() const noexcept;
    const PitchBend* asPitchBend() const noexcept;
    const ChannelAftertouch* asChannelAftertouch() const noexcept;
    const PolyAftertouch* asPolyAftertouch() const noexcept;
    const ProgramChange* asProgramChange() const noexcept;
    const SysEx* asSysEx() const noexcept;

    template <class Visitor>
    decltype(auto) visit(Visitor&& vis) const
    {
        return std::visit(std::forward<Visitor>(vis), payload);
    }

    bool operator<(const Event& other) const noexcept
    {
        return sampleOffset < other.sampleOffset;
    }

private:
    using Payload = std::variant<NoteOn,
                                 NoteOff,
                                 ControlChange,
                                 PitchBend,
                                 ChannelAftertouch,
                                 PolyAftertouch,
                                 ProgramChange,
                                 SysEx>;

    Payload payload = NoteOn {};
};

// A block's events plus a fixed arena for long SysEx; see README.md. Only add(),
// push_back(), addSysEx() and addFrom() copy a long message's bytes.
struct Buffer : Vector<Event>
{
    Buffer() = default;
    Buffer(const Buffer& other);
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(const Buffer& other);
    Buffer& operator=(Buffer&& other) noexcept;

    // False, nothing added, when the arena is full. Audio-thread callers reserve
    // the event storage first.
    bool add(const Event& event) noexcept;
    bool push_back(const Event& event) noexcept { return add(event); }

    // False when the arena is full, `bytes` is null or `size` is not positive.
    bool addSysEx(const uint8_t* bytes, int size, int sampleOffset = 0) noexcept;

    void clear() noexcept;

    // Host thread. Never shrinks the arena.
    void reserveSysEx(int bytes);

    int sysExCapacity() const noexcept { return arena.size(); }
    int sysExUsed() const noexcept { return arenaUsed; }

    // Since the last clear().
    int sysExDropped() const noexcept { return dropped; }

    void addFrom(const Buffer& other) noexcept;

    // Stable and allocation-free: audio-thread safe.
    void sortByOffset() noexcept;

private:
    void rebase(const uint8_t* from, int size, const uint8_t* to) noexcept;

    Vector<uint8_t> arena;
    int arenaUsed = 0;
    int dropped = 0;
};

// nullopt for SysEx, system messages and short payloads. Allocation-free.
std::optional<Event>
    convertMidi(const std::uint8_t* bytes, int size, int sampleOffset = 0) noexcept;

struct RawBytes
{
    static constexpr int maxBytes = SysEx::maxBytes;

    std::array<std::uint8_t, maxBytes> data {};
    int size = 0;

    const std::uint8_t* begin() const noexcept { return data.data(); }
    const std::uint8_t* end() const noexcept { return data.data() + size; }
};

// Inverse of convertMidi. Allocation-free. Empty for a SysEx longer than
// RawBytes::maxBytes; use wireBytes() for those.
RawBytes toBytes(const Event& event) noexcept;

// Any length. The result may point into `scratch`. Allocation-free.
Span<const std::uint8_t> wireBytes(const Event& event, RawBytes& scratch) noexcept;

// nullopt for anything but a channel message. Allocation-free.
std::optional<RawBytes> channelMessageBytes(const Event& event) noexcept;

std::string toString(const Event& event);

} // namespace MakeASound::MIDI
