#pragma once

#include "../Common/Common.h"
#include "../Realtime/SPSCQueue.h"
#include "MidiInfo.h"
#include "MidiParser.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace MakeASound
{

// Shared by a backend's inputs. The MIDI thread raises the flags; the backend
// publishes them from a thread that may notify.
struct MidiInputFlags
{
    static constexpr auto ignoreClock = std::uint8_t {1};
    static constexpr auto ignoreActiveSense = std::uint8_t {2};

    void setIgnoredTypes(bool clock, bool activeSense) noexcept;

    std::atomic<bool> overflowed {false};
    std::atomic<bool> droppedSysEx {false};
    std::atomic<std::uint8_t> ignoredTypes {ignoreClock | ignoreActiveSense};
};

// One open input: parses its bytes and hands each message to the callback or the
// queue. feed() and drainInto() are allocation-free.
class MidiInputPipe
{
public:
    static constexpr auto queueCapacity = 2048;

    using Queue = SPSCQueue<MidiInputEvent, queueCapacity>;

    // An empty callback is queue mode. Allocates: call it before the MIDI thread
    // can reach the port.
    void open(int portIdToUse,
              const MidiInputCallback& callbackToUse,
              int sysExBytes,
              MidiTimePoint epochToUse,
              MidiInputFlags& flagsToUse);

    // MIDI thread. Empty `bytes` still runs the SysEx timeout.
    void feed(Span<const std::uint8_t> bytes, MidiTimePoint timestamp) noexcept;

    // feed() in two halves: loadIgnoredTypes() once, then parse() per chunk.
    void loadIgnoredTypes() noexcept;
    void parse(Span<const std::uint8_t> bytes, MidiTimePoint timestamp) noexcept;

    // Appends. One draining thread at a time.
    void drainInto(Vector<MidiInputEvent>& out) noexcept;

    int getPortId() const noexcept { return portId; }

private:
    void deliver(const MidiMessageView& message) noexcept;

    int portId {};
    MidiInputCallback callback;

    MidiParser parser;
    std::vector<std::uint8_t> sysExStorage;
    MidiMessage scratch;

    MidiTimePoint epoch {};
    MidiInputFlags* flags {};

    // Null in callback mode.
    OwningPointer<Queue> queue;
};

} // namespace MakeASound
