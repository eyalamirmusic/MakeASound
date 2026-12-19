#pragma once

#include "../Common/Common.h"
#include "../Devices/DeviceInfo.h"
#include "MidiInfo.h"

#include <eacp/Core/Threads/Mutex.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace MakeASound
{

// One per platform, made by makeMidiBackend(). Port ids are MidiPortRegistry slots.
class MidiBackend
{
public:
    MidiBackend();
    virtual ~MidiBackend() = default;

    virtual Vector<MidiPortInfo> getInputPorts() = 0;
    virtual Vector<MidiPortInfo> getOutputPorts() = 0;

    virtual bool isAvailable() const = 0;
    virtual Error getLastError() const = 0;

    // An empty callback is queue mode, drained by drainMessages(); otherwise `cb`
    // runs on the platform's MIDI thread.
    virtual Error openInput(int portId, const MidiInputCallback& cb) = 0;
    virtual std::optional<int> openVirtualInput(const std::string& name,
                                                const MidiInputCallback& cb) = 0;

    virtual void closeInput(int portId) = 0;
    virtual void closeAllInputs() = 0;
    virtual bool isInputOpen(int portId) const = 0;
    virtual Vector<int> getOpenInputPorts() const = 0;
    virtual void drainMessages(Vector<MidiInputEvent>& out) = 0;

    virtual Error openOutput(int portId) = 0;
    virtual Error openVirtualOutput(const std::string& name) = 0;
    virtual void closeOutput() = 0;
    virtual bool isOutputOpen() const = 0;

    virtual Error sendMessage(const std::uint8_t* bytes, std::size_t size) = 0;

    static constexpr int defaultMaxSysExBytes = 64 * 1024;

    // Applies to ports opened after the call. A longer dump is dropped with
    // SysExDropped.
    void setMaxSysExBytes(int bytes);
    int getMaxSysExBytes() const { return maxSysExBytes; }

    // Both default to true. An override applies the flags to its open ports, then
    // calls this.
    virtual void setIgnoredTypes(bool clock, bool activeSense);

    // `cb` runs on whichever platform thread raised the notification.
    void setNotificationCallback(const MidiNotificationCallback& cb);

    // Any thread.
    Vector<MidiNotification> takeNotifications();

protected:
    // Feeds both the callback and the takeNotifications() queue.
    void notifyHost(MidiNotification notification);

    int maxSysExBytes {defaultMaxSysExBytes};
    bool ignoreClock {true};
    bool ignoreActiveSense {true};

private:
    mutable eacp::Threads::Mutex notificationMutex;
    MidiNotificationCallback notificationCallback;
    Vector<MidiNotification> pendingNotifications;
};

OwningPointer<MidiBackend> makeMidiBackend();

} // namespace MakeASound
