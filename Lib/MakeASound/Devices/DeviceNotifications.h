#pragma once

#include "../Common/Common.h"
#include "DeviceInfo.h"

#include <eacp/Core/Threads/Mutex.h>

#include <memory>

namespace MakeASound
{

// Internal: where every stream backend's notifications reach the host.
class DeviceNotifications
{
public:
    DeviceNotifications();

    // Any thread, the callback included. It runs on the notifying thread, and one
    // notification in flight may still reach the old callback after this returns.
    void setCallback(const NotificationCallback& cb);

    // Any thread, the audio thread included.
    void notify(DeviceNotification notification);

    // Any thread.
    Vector<DeviceNotification> take();

private:
    eacp::Threads::Mutex mutex;
    Vector<DeviceNotification> pending;
    std::shared_ptr<const NotificationCallback> callback;
};

} // namespace MakeASound
