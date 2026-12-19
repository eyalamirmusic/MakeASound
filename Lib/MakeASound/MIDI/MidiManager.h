#pragma once

#include "../Common/Common.h"
#include "../Devices/DeviceInfo.h"
#include "MidiInfo.h"

#include <optional>

namespace MakeASound
{
class MidiBackend;

class MidiManager
{
public:
    MidiManager();
    ~MidiManager();

    // The clock MidiInputEvent::arrival is stamped on.
    static MidiTimePoint now();

    // Host thread only.
    Vector<MidiPortInfo> getInputPorts() const;
    Vector<MidiPortInfo> getOutputPorts() const;

    // False when the platform has no MIDI system (Linux without snd-seq).
    bool isAvailable() const;

    Error getLastError() const;

    // Queue mode: events wait for drainMessages().
    Error openInput(int portId);

    // `cb` runs on the platform's MIDI thread. Copy what you keep of the message.
    Error openInput(int portId, const MidiInputCallback& cb);

    // A negative portId, or nullopt on Windows and the iOS simulator.
    std::optional<int> openVirtualInput(const std::string& name);
    std::optional<int> openVirtualInput(const std::string& name,
                                        const MidiInputCallback& cb);

    // Before openInput. A longer dump raises SysExDropped. Queue mode carries only
    // dumps up to MIDI::SysEx::maxBytes.
    void setMaxSysExBytes(int bytes);
    int getMaxSysExBytes() const;

    // Both filtered by default. Applies to ports already open.
    void setIgnoredTypes(bool clock, bool activeSense);

    void closeInput(int portId);
    void closeAllInputs();
    bool isInputOpen(int portId) const;
    Vector<int> getOpenInputPorts() const;

    // Audio-thread safe. Returns empty while a port opens or closes; the events
    // keep for the next block.
    void drainMessages(MidiEvents& out);

    Error openOutput(int portId);

    // Replaces any open output. No virtual ports on Windows.
    Error openVirtualOutput(const std::string& name);

    void closeOutput();
    bool isOutputOpen() const;

    // INVALID_USE with no output open. On Windows a SysEx send blocks until it is
    // on the wire.
    Error sendMessage(const MidiMessage& message);
    Error sendMessage(const std::uint8_t* bytes, std::size_t size);
    Error sendMessage(const MIDI::Event& event);

    // `cb` runs on whichever platform thread raised the notification: keep it
    // realtime-safe.
    void setNotificationCallback(const MidiNotificationCallback& cb) const;

    // Since the last call; past 64 undrained the newest are dropped.
    Vector<MidiNotification> drainNotifications() const;

private:
    OwningPointer<MidiBackend> pimpl;
};

} // namespace MakeASound
