#pragma once

#include "../Common/Common.h"

#include <functional>

namespace MakeASound
{

// The platform's "something about the devices changed". Made, used and destroyed on
// one thread; on Windows that thread keeps a COM apartment for as long.
class DeviceEvents
{
public:
    virtual ~DeviceEvents() = default;

    // Before each enumeration: also watches the devices present now.
    virtual void followDevices() {}
};

// onEvent runs on any thread, and may run once more after destruction. Null where
// the platform has no events.
OwningPointer<DeviceEvents> watchDeviceEvents(const std::function<void()>& onEvent);

} // namespace MakeASound
