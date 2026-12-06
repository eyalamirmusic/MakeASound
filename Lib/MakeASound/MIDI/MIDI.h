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

// A whole F0..F7 message. Up to inlineBytes live in the event itself, which covers
// the short control messages (GM/GS/XG reset, MTC, master volume, an identity
// reply). A longer one keeps only the address of its bytes, so the event stays
// small: a Buffer holds them in its own arena (Buffer::add and addSysEx copy them
// there), and an event made by Event::sysExReferring points wherever it was told.
// Read the bytes through bytes()/begin()/end(), never through `data`, which for
// a long message holds the address rather than the payload.
//
// The device queues carry only inline SysEx; a longer dump from a port needs
// callback mode, which has no cap.
struct SysEx
{
    static constexpr int inlineBytes = 32;

    // The old name of inlineBytes: the most an Event holds by itself, and the
    // most the device queues carry.
    static constexpr int maxBytes = inlineBytes;

    std::array<uint8_t, inlineBytes> data {};
    int size = 0;

    bool isInline() const noexcept { return size <= inlineBytes; }

    // The message's bytes, inline or not; `size` of them.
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

    // 0..15 for voice/channel messages; -1 for SysEx and anything else
    // where a MIDI channel is not meaningful.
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

    // Asserts in debug and yields an empty SysEx if `bytes` is null or
    // `size` is out of [0, SysEx::inlineBytes]. A longer one goes through
    // Buffer::addSysEx, or sysExReferring.
    static Event
        sysEx(const uint8_t* bytes, int size, int sampleOffset = 0) noexcept;

    // Any length. Up to SysEx::inlineBytes it is copied, as sysEx() does; past
    // that the event refers to `bytes`, which must outlive it, until a Buffer's
    // add() copies them into that buffer's arena. This is how an adapter hands a
    // host's dump to PluginWrapper::pushMidiIn without a copy of its own. Empty
    // when `bytes` is null or `size` is not positive.
    static Event sysExReferring(const uint8_t* bytes,
                                int size,
                                int sampleOffset = 0) noexcept;

    // sysExReferring for a host's unsigned size: nullopt when `bytes` is null or
    // `size` is 0 or past INT_MAX.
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

// A block's events, plus a byte arena for SysEx longer than SysEx::inlineBytes.
// The arena is sized once by reserveSysEx() (zero until then) and never grows on
// its own: add() and addSysEx() copy a long message's bytes into it, and when it
// cannot hold them they drop the message and count it in sysExDropped(), rather
// than allocate. clear() empties both. Short events never touch the arena.
//
// Copying a buffer copies its arena and points the copies' events at it; moving
// one keeps the arena's storage, so its events stay valid. Only add(),
// push_back(), addSysEx() and addFrom() copy a long message's bytes: the Vector
// members that insert (insert, create, assign, ...) copy the event as it is, so
// a long SysEx added through them still refers to its old bytes.
struct Buffer : Vector<Event>
{
    Buffer() = default;
    Buffer(const Buffer& other);
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(const Buffer& other);
    Buffer& operator=(Buffer&& other) noexcept;

    // The event, a long SysEx with its bytes copied into the arena. False, and
    // nothing added, when the arena has no room for them. The event storage
    // grows as a Vector's does, so audio-thread callers reserve it and check
    // capacity() first.
    bool add(const Event& event) noexcept;
    bool push_back(const Event& event) noexcept { return add(event); }

    // A SysEx of any length, its bytes copied: inline up to SysEx::inlineBytes,
    // into the arena past it. False (and counted, past the inline size) when the
    // arena is full, or when `bytes` is null or `size` is not positive.
    bool addSysEx(const uint8_t* bytes, int size, int sampleOffset = 0) noexcept;

    // Every event, and the arena's bytes and drop count.
    void clear() noexcept;

    // Host thread. Grows the arena to at least `bytes`, keeping what it holds;
    // never shrinks it.
    void reserveSysEx(int bytes);

    int sysExCapacity() const noexcept { return arena.size(); }
    int sysExUsed() const noexcept { return arenaUsed; }

    // Long SysEx dropped for want of arena room since the last clear().
    int sysExDropped() const noexcept { return dropped; }

    void addFrom(const Buffer& other) noexcept;

    // Stable (ties keep insertion order, so a note-off still precedes a
    // note-on at the same offset) and allocation-free: audio-thread safe.
    void sortByOffset() noexcept;

private:
    // Points every long SysEx that refers into [from, from + size) at the same
    // place in `to`.
    void rebase(const uint8_t* from, int size, const uint8_t* to) noexcept;

    Vector<uint8_t> arena;
    int arenaUsed = 0;
    int dropped = 0;
};

// nullopt for messages that don't map (SysEx, MTC, song-position, undersized
// payloads). Allocation-free — callable from any real-time thread.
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

// Inverse of convertMidi: normalized floats are quantized to 7-bit / 14-bit
// and clamped to range. Allocation-free. Empty for a SysEx longer than
// RawBytes::maxBytes, which wireBytes() carries whole.
RawBytes toBytes(const Event& event) noexcept;

// The event as bytes on the wire: a SysEx's own bytes at any length, anything
// else encoded by toBytes() into `scratch`, which the result may point into.
// Empty for an event with no bytes. Allocation-free.
Span<const std::uint8_t> wireBytes(const Event& event, RawBytes& scratch) noexcept;

// toBytes() for a one-to-three-byte channel message; nullopt for a SysEx or
// anything else. Allocation-free.
std::optional<RawBytes> channelMessageBytes(const Event& event) noexcept;

std::string toString(const Event& event);

} // namespace MakeASound::MIDI
