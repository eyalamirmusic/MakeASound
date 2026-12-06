#include "MIDI.h"
#include "MidiValues.h"

#include "../Common/Algorithms.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace MakeASound::MIDI
{

Buffer::Buffer(const Buffer& other)
    : Vector<Event>(other)
    , arena(other.arena)
    , arenaUsed(other.arenaUsed)
    , dropped(other.dropped)
{
    rebase(other.arena.data(), other.arenaUsed, arena.data());
}

Buffer::Buffer(Buffer&& other) noexcept
    : Vector<Event>(std::move(other))
    , arena(std::move(other.arena))
    , arenaUsed(std::exchange(other.arenaUsed, 0))
    , dropped(std::exchange(other.dropped, 0))
{
}

Buffer& Buffer::operator=(const Buffer& other)
{
    if (this != &other)
    {
        Vector<Event>::operator=(other);
        arena = other.arena;
        arenaUsed = other.arenaUsed;
        dropped = other.dropped;
        rebase(other.arena.data(), other.arenaUsed, arena.data());
    }

    return *this;
}

Buffer& Buffer::operator=(Buffer&& other) noexcept
{
    if (this != &other)
    {
        Vector<Event>::operator=(std::move(other));
        arena = std::move(other.arena);
        arenaUsed = std::exchange(other.arenaUsed, 0);
        dropped = std::exchange(other.dropped, 0);
    }

    return *this;
}

bool Buffer::add(const Event& event) noexcept
{
    if (const auto* sysEx = event.asSysEx(); sysEx != nullptr && !sysEx->isInline())
    {
        auto channel = event.channel;

        if (!addSysEx(sysEx->bytes(), sysEx->size, event.sampleOffset))
            return false;

        back().channel = channel;
        return true;
    }

    Vector<Event>::add(event);
    return true;
}

bool Buffer::addSysEx(const uint8_t* bytes, int size, int sampleOffset) noexcept
{
    if (bytes == nullptr || size <= 0)
        return false;

    if (size <= SysEx::inlineBytes)
    {
        Vector<Event>::add(Event::sysEx(bytes, size, sampleOffset));
        return true;
    }

    if (size > arena.size() - arenaUsed)
    {
        ++dropped;
        return false;
    }

    // memmove: the source may be this arena's own bytes (a buffer adding one of
    // its events again), which never overlap the free space, but costs nothing.
    auto* copy = arena.data() + arenaUsed;
    std::memmove(copy, bytes, static_cast<size_t>(size));
    arenaUsed += size;

    Vector<Event>::add(Event::sysExReferring(copy, size, sampleOffset));
    return true;
}

void Buffer::clear() noexcept
{
    Vector<Event>::clear();
    arenaUsed = 0;
    dropped = 0;
}

void Buffer::reserveSysEx(int bytes)
{
    if (bytes <= arena.size())
        return;

    auto grown = Vector<uint8_t>(bytes);

    if (arenaUsed > 0)
        std::memcpy(grown.data(), arena.data(), static_cast<size_t>(arenaUsed));

    rebase(arena.data(), arenaUsed, grown.data());
    arena = std::move(grown);
}

void Buffer::rebase(const uint8_t* from, int size, const uint8_t* to) noexcept
{
    if (size <= 0 || from == to)
        return;

    // As integers: the event may point anywhere, and ordering unrelated
    // pointers is unspecified.
    auto start = reinterpret_cast<std::uintptr_t>(from);

    for (auto& event: *this)
    {
        const auto* sysEx = event.asSysEx();

        if (sysEx == nullptr || sysEx->isInline())
            continue;

        auto at = reinterpret_cast<std::uintptr_t>(sysEx->bytes());

        if (at < start || at >= start + static_cast<std::uintptr_t>(size))
            continue;

        auto channel = event.channel;
        event = Event::sysExReferring(
            to + (at - start), sysEx->size, event.sampleOffset);
        event.channel = channel;
    }
}

void Buffer::addFrom(const Buffer& other) noexcept
{
    // The merged size, not the source's: a destination that is already holding a
    // block hits its capacity mid-loop otherwise, and grows a step at a time.
    reserveAtLeast(size() + other.size());

    for (auto& e: other)
        add(e);
}

void Buffer::sortByOffset() noexcept
{
    Algorithms::stableInsertionSort(*this);
}

Event Event::noteOn(int channel,
                    int pitch,
                    float velocity,
                    int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = NoteOn {.pitch = pitch, .velocity = velocity};
    return event;
}

Event Event::noteOff(int channel,
                     int pitch,
                     float velocity,
                     int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = NoteOff {.pitch = pitch, .velocity = velocity};
    return event;
}

Event Event::controlChange(int channel,
                           int controller,
                           float value,
                           int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = ControlChange {.controller = controller, .value = value};
    return event;
}

Event Event::pitchBend(int channel, float value, int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = PitchBend {.value = value};
    return event;
}

Event Event::channelAftertouch(int channel,
                               float pressure,
                               int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = ChannelAftertouch {.pressure = pressure};
    return event;
}

Event Event::polyAftertouch(int channel,
                            int pitch,
                            float pressure,
                            int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = PolyAftertouch {.pitch = pitch, .pressure = pressure};
    return event;
}

Event Event::programChange(int channel, int program, int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = channel;
    event.payload = ProgramChange {.program = program};
    return event;
}

Event Event::sysEx(const uint8_t* bytes, int size, int sampleOffset) noexcept
{
    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = -1;

    auto sysEx = SysEx {};

    // Malformed input still yields an event, so audio-thread callers can
    // push it without branching.
    assert(bytes != nullptr && size >= 0 && size <= SysEx::maxBytes
           && "SysEx payload exceeds MIDI::SysEx::maxBytes");

    if (bytes != nullptr && size > 0 && size <= SysEx::maxBytes)
    {
        std::memcpy(sysEx.data.data(), bytes, static_cast<size_t>(size));
        sysEx.size = size;
    }

    event.payload = sysEx;
    return event;
}

Event Event::sysExReferring(const uint8_t* bytes,
                            int size,
                            int sampleOffset) noexcept
{
    if (bytes != nullptr && size > 0 && size <= SysEx::inlineBytes)
        return sysEx(bytes, size, sampleOffset);

    auto event = Event {};
    event.sampleOffset = sampleOffset;
    event.channel = -1;

    auto message = SysEx {};

    // Past the inline size, `data` holds the address (SysEx::bytes reads it).
    if (bytes != nullptr && size > 0)
    {
        std::memcpy(message.data.data(), &bytes, sizeof(bytes));
        message.size = size;
    }

    event.payload = message;
    return event;
}

std::optional<Event> Event::checkedSysExReferring(const uint8_t* bytes,
                                                  std::uint32_t size,
                                                  int sampleOffset) noexcept
{
    if (bytes == nullptr || size == 0
        || size > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
        return std::nullopt;

    return sysExReferring(bytes, static_cast<int>(size), sampleOffset);
}

bool Event::isNoteOn() const noexcept
{
    return std::holds_alternative<NoteOn>(payload);
}
bool Event::isNoteOff() const noexcept
{
    return std::holds_alternative<NoteOff>(payload);
}
bool Event::isControlChange() const noexcept
{
    return std::holds_alternative<ControlChange>(payload);
}
bool Event::isPitchBend() const noexcept
{
    return std::holds_alternative<PitchBend>(payload);
}
bool Event::isChannelAftertouch() const noexcept
{
    return std::holds_alternative<ChannelAftertouch>(payload);
}
bool Event::isPolyAftertouch() const noexcept
{
    return std::holds_alternative<PolyAftertouch>(payload);
}
bool Event::isProgramChange() const noexcept
{
    return std::holds_alternative<ProgramChange>(payload);
}
bool Event::isSysEx() const noexcept
{
    return std::holds_alternative<SysEx>(payload);
}

const NoteOn* Event::asNoteOn() const noexcept
{
    return std::get_if<NoteOn>(&payload);
}
const NoteOff* Event::asNoteOff() const noexcept
{
    return std::get_if<NoteOff>(&payload);
}
const ControlChange* Event::asControlChange() const noexcept
{
    return std::get_if<ControlChange>(&payload);
}
const PitchBend* Event::asPitchBend() const noexcept
{
    return std::get_if<PitchBend>(&payload);
}
const ChannelAftertouch* Event::asChannelAftertouch() const noexcept
{
    return std::get_if<ChannelAftertouch>(&payload);
}
const PolyAftertouch* Event::asPolyAftertouch() const noexcept
{
    return std::get_if<PolyAftertouch>(&payload);
}
const ProgramChange* Event::asProgramChange() const noexcept
{
    return std::get_if<ProgramChange>(&payload);
}
const SysEx* Event::asSysEx() const noexcept
{
    return std::get_if<SysEx>(&payload);
}

std::optional<Event>
    convertMidi(const std::uint8_t* bytes, int size, int sampleOffset) noexcept
{
    if (bytes == nullptr || size <= 0)
        return std::nullopt;

    auto status = static_cast<int>(bytes[0] & 0xF0);
    auto channel = static_cast<int>(bytes[0] & 0x0F);

    auto byteAt = [&](int i) -> int
    { return i < size ? static_cast<int>(bytes[i]) : 0; };

    if (status == 0x90 && size >= 3)
    {
        auto vel = byteAt(2);
        if (vel == 0)
            return Event::noteOff(channel, byteAt(1), 0.f, sampleOffset);
        return Event::noteOn(channel, byteAt(1), from7Bit(vel), sampleOffset);
    }
    if (status == 0x80 && size >= 3)
        return Event::noteOff(channel, byteAt(1), from7Bit(byteAt(2)), sampleOffset);
    if (status == 0xB0 && size >= 3)
        return Event::controlChange(
            channel, byteAt(1), from7Bit(byteAt(2)), sampleOffset);
    if (status == 0xE0 && size >= 3)
        return Event::pitchBend(
            channel, bendFrom14Bit((byteAt(2) << 7) | byteAt(1)), sampleOffset);
    if (status == 0xD0 && size >= 2)
        return Event::channelAftertouch(channel, from7Bit(byteAt(1)), sampleOffset);
    if (status == 0xA0 && size >= 3)
        return Event::polyAftertouch(
            channel, byteAt(1), from7Bit(byteAt(2)), sampleOffset);
    if (status == 0xC0 && size >= 2)
        return Event::programChange(channel, byteAt(1), sampleOffset);

    return std::nullopt;
}

namespace
{
int statusByte(int status, int channel) noexcept
{
    return status | (channel & 0x0F);
}
} // namespace

RawBytes toBytes(const Event& event) noexcept
{
    auto out = RawBytes {};

    auto push = [&](int byte) noexcept
    {
        if (out.size < RawBytes::maxBytes)
            out.data[static_cast<std::size_t>(out.size++)] =
                static_cast<std::uint8_t>(byte);
    };

    event.visit(overloaded {
        [&](const NoteOn& n)
        {
            push(statusByte(0x90, event.channel));
            push(n.pitch & 0x7F);
            push(to7Bit(n.velocity));
        },
        [&](const NoteOff& n)
        {
            push(statusByte(0x80, event.channel));
            push(n.pitch & 0x7F);
            push(to7Bit(n.velocity));
        },
        [&](const ControlChange& cc)
        {
            push(statusByte(0xB0, event.channel));
            push(cc.controller & 0x7F);
            push(to7Bit(cc.value));
        },
        [&](const PitchBend& pb)
        {
            auto bend = bendToBytes(pb.value);
            push(statusByte(0xE0, event.channel));
            push(bend.lsb);
            push(bend.msb);
        },
        [&](const ChannelAftertouch& at)
        {
            push(statusByte(0xD0, event.channel));
            push(to7Bit(at.pressure));
        },
        [&](const PolyAftertouch& pa)
        {
            push(statusByte(0xA0, event.channel));
            push(pa.pitch & 0x7F);
            push(to7Bit(pa.pressure));
        },
        [&](const ProgramChange& pc)
        {
            push(statusByte(0xC0, event.channel));
            push(pc.program & 0x7F);
        },
        [&](const SysEx& sx)
        {
            // Whole or not at all: a truncated dump is a malformed message.
            if (sx.size > RawBytes::maxBytes)
                return;

            for (auto byte: sx)
                push(byte);
        },
    });

    return out;
}

Span<const std::uint8_t> wireBytes(const Event& event, RawBytes& scratch) noexcept
{
    if (const auto* sysEx = event.asSysEx())
        return {sysEx->bytes(), sysEx->size};

    scratch = toBytes(event);
    return {scratch.data.data(), scratch.size};
}

std::optional<RawBytes> channelMessageBytes(const Event& event) noexcept
{
    if (event.isSysEx())
        return std::nullopt;

    auto bytes = toBytes(event);

    if (bytes.size <= 0 || bytes.size > 3 || (bytes.data[0] & 0x80) == 0
        || bytes.data[0] >= 0xF0)
        return std::nullopt;

    return bytes;
}

std::string toString(const Event& event)
{
    char buf[192];

    auto renderChannel = [&]() -> std::string
    {
        if (event.channel < 0)
            return {};
        char c[16];
        std::snprintf(c, sizeof c, " ch=%d", event.channel);
        return c;
    };

    return event.visit(overloaded {
        [&](const NoteOn& n)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "NoteOn%s pitch=%d vel=%.3f @%d",
                          renderChannel().c_str(),
                          n.pitch,
                          static_cast<double>(n.velocity),
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const NoteOff& n)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "NoteOff%s pitch=%d vel=%.3f @%d",
                          renderChannel().c_str(),
                          n.pitch,
                          static_cast<double>(n.velocity),
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const ControlChange& cc)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "CC%s #%d value=%.3f @%d",
                          renderChannel().c_str(),
                          cc.controller,
                          static_cast<double>(cc.value),
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const PitchBend& pb)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "PitchBend%s value=%.3f @%d",
                          renderChannel().c_str(),
                          static_cast<double>(pb.value),
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const ChannelAftertouch& at)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "ChannelAftertouch%s pressure=%.3f @%d",
                          renderChannel().c_str(),
                          static_cast<double>(at.pressure),
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const PolyAftertouch& pa)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "PolyAftertouch%s pitch=%d pressure=%.3f @%d",
                          renderChannel().c_str(),
                          pa.pitch,
                          static_cast<double>(pa.pressure),
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const ProgramChange& pc)
        {
            std::snprintf(buf,
                          sizeof buf,
                          "ProgramChange%s program=%d @%d",
                          renderChannel().c_str(),
                          pc.program,
                          event.sampleOffset);
            return std::string {buf};
        },
        [&](const SysEx& sx)
        {
            auto out = std::string {"SysEx ["};
            const auto* bytes = sx.bytes();
            for (auto i = 0; i < sx.size; ++i)
            {
                char byte[6];
                std::snprintf(
                    byte, sizeof byte, "%s%02X", i == 0 ? "" : " ", bytes[i]);
                out += byte;
            }
            char tail[32];
            std::snprintf(tail, sizeof tail, "] @%d", event.sampleOffset);
            out += tail;
            return out;
        },
    });
}

} // namespace MakeASound::MIDI
