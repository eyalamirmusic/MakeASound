#pragma once

#include "StreamBackend.h"

namespace MakeASound
{

// Internal: a device system, which lists devices and runs streams on them.
// See README.md.
class DeviceBackend : public StreamBackend
{
public:
    // Whether setBackend(backendToUse) is this system's to answer.
    virtual bool handles(Backend backendToUse) const = 0;

    // Probed once and cached.
    virtual const Vector<Backend>& getAvailableBackends() = 0;

    // Unknown when the last setBackend failed.
    virtual Backend getBackend() const = 0;

    // Stops any running stream; device ids from the old backend are invalid after.
    virtual Error setBackend(Backend backendToUse) = 0;

    virtual Vector<DeviceInfo> getDevices() = 0;
    virtual DeviceInfo getDefaultInputDevice() = 0;
    virtual DeviceInfo getDefaultOutputDevice() = 0;

    // The block sizes to offer; the platform's own answer unless overridden.
    virtual Vector<int> getBlockSizes(const DeviceInfo& device);

    // Whether the running stream's driver may have a settings window of its own.
    virtual bool hasControlPanel() const { return false; }

    // Returns at once, whatever the window does; NOT_SUPPORTED without one.
    virtual Error openControlPanel() { return Error::NOT_SUPPORTED; }
};

// Every device system in this build. The first that handles a Backend gets it; the
// last handles them all, Unknown included.
EA::OwnedVector<DeviceBackend> makeDeviceBackends();

// The systems beside miniaudio: ASIO-Factory.cpp with MAKEASOUND_ENABLE_ASIO,
// ExtraBackends-Default.cpp (none) otherwise.
void addExtraBackends(EA::OwnedVector<DeviceBackend>& backends);

} // namespace MakeASound
