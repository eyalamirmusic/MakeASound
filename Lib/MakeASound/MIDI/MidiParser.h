#pragma once

#include "../Common/Common.h"
#include "MidiInfo.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace MakeASound
{

namespace MidiStatus
{
constexpr auto sysExStart = std::uint8_t {0xF0};
constexpr auto mtcQuarterFrame = std::uint8_t {0xF1};
constexpr auto songPosition = std::uint8_t {0xF2};
constexpr auto songSelect = std::uint8_t {0xF3};
constexpr auto tuneRequest = std::uint8_t {0xF6};
constexpr auto sysExEnd = std::uint8_t {0xF7};
constexpr auto timingClock = std::uint8_t {0xF8};
constexpr auto activeSensing = std::uint8_t {0xFE};
} // namespace MidiStatus

// Status byte included. 0 for a data byte, SysEx and the undefined system bytes.
int midiMessageLength(std::uint8_t status) noexcept;

// Valid only during the sink call: copy what you keep.
struct MidiMessageView
{
    Span<const std::uint8_t> bytes;
    MidiTimePoint timestamp {};
};

// Non-owning and allocation-free: the callable must outlive the feed() call.
template <class... Args>
class MidiSink
{
public:
    MidiSink() = default;

    template <class Fn>
        requires(!std::is_same_v<std::remove_cvref_t<Fn>, MidiSink>)
    MidiSink(Fn&& fn) noexcept
        : target(const_cast<void*>(static_cast<const void*>(std::addressof(fn))))
        , invoke(
              [](void* self, Args... args)
              {
                  using Target = std::remove_reference_t<Fn>;
                  (*static_cast<Target*>(self))(args...);
              })
    {
    }

    void operator()(Args... args) const
    {
        if (invoke != nullptr)
            invoke(target, args...);
    }

private:
    void* target = nullptr;
    void (*invoke)(void*, Args...) = nullptr;
};

using MidiMessageSink = MidiSink<const MidiMessageView&>;

// The dropped dump's byte count, framing bytes included.
using MidiSysExDropSink = MidiSink<int>;

// MIDI 1.0 byte-stream parser. Allocation- and lock-free: safe on the MIDI thread.
class MidiParser
{
public:
    using Milliseconds = std::chrono::milliseconds;

    static constexpr auto defaultSysExTimeout = Milliseconds {1000};

    MidiParser() = default;
    explicit MidiParser(Span<std::uint8_t> buffer) noexcept;

    // A longer dump is dropped. Resets any dump in flight.
    void setSysExBuffer(Span<std::uint8_t> buffer) noexcept;

    // A message spanning feeds keeps its first feed's timestamp. Empty `bytes`
    // still runs the SysEx timeout.
    void feed(Span<const std::uint8_t> bytes,
              MidiTimePoint timestamp,
              MidiMessageSink onMessage,
              MidiSysExDropSink onSysExDropped = {}) noexcept;

    void reset() noexcept;

    // Both filtered by default.
    void setIgnoredTypes(bool clock, bool activeSense) noexcept;

    // Measured against the timestamps fed in.
    void setSysExTimeout(Milliseconds timeout) noexcept;

    bool isInSysEx() const noexcept { return inSysEx; }

private:
    void parse(std::uint8_t byte,
               MidiTimePoint timestamp,
               const MidiMessageSink& onMessage,
               const MidiSysExDropSink& onSysExDropped) noexcept;

    void beginSysEx(MidiTimePoint timestamp) noexcept;
    void appendSysEx(std::uint8_t byte) noexcept;
    void endSysEx(const MidiMessageSink& onMessage,
                  const MidiSysExDropSink& onSysExDropped) noexcept;
    void dropSysEx(const MidiSysExDropSink& onSysExDropped) noexcept;

    static void emit(const std::uint8_t* data,
                     int size,
                     MidiTimePoint timestamp,
                     const MidiMessageSink& onMessage) noexcept;

    Span<std::uint8_t> sysExBuffer;
    Milliseconds sysExTimeout = defaultSysExTimeout;

    std::array<std::uint8_t, 3> pending {};
    int pendingLength = 0;
    int pendingExpected = 0;
    MidiTimePoint pendingTime {};

    std::uint8_t runningStatus = 0;

    bool inSysEx = false;
    bool sysExOverflowed = false;
    int sysExLength = 0;
    int sysExSeen = 0;
    MidiTimePoint sysExStartTime {};
    MidiTimePoint sysExActivity {};

    bool ignoreClock = true;
    bool ignoreActiveSense = true;
};

} // namespace MakeASound
