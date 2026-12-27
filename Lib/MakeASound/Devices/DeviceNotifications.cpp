#include "DeviceNotifications.h"

namespace MakeASound
{

namespace
{
constexpr auto kMaxPendingDeviceNotifications = 64;
}

DeviceNotifications::DeviceNotifications()
{
    pending.reserve(kMaxPendingDeviceNotifications);
}

void DeviceNotifications::setCallback(const NotificationCallback& cb)
{
    auto replacement = std::shared_ptr<const NotificationCallback> {};

    if (cb)
        replacement = std::make_shared<const NotificationCallback>(cb);

    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        callback.swap(replacement);
    }
}

void DeviceNotifications::notify(DeviceNotification notification)
{
    auto hostCallback = std::shared_ptr<const NotificationCallback> {};

    {
        auto lock = eacp::Threads::ScopedLock(mutex);

        if (pending.size() < kMaxPendingDeviceNotifications)
            pending.add(notification);

        hostCallback = callback;
    }

    if (hostCallback)
        (*hostCallback)(notification);
}

Vector<DeviceNotification> DeviceNotifications::take()
{
    auto lock = eacp::Threads::ScopedLock(mutex);

    auto taken = pending;
    pending.clear();

    return taken;
}

} // namespace MakeASound
