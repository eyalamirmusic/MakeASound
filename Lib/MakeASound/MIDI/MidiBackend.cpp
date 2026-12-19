#include "MidiBackend.h"

#include <algorithm>

namespace MakeASound
{
namespace
{
constexpr auto kMaxPendingNotifications = 64;
constexpr auto kMinSysExBytes = 8;
} // namespace

MidiBackend::MidiBackend()
{
    pendingNotifications.reserve(kMaxPendingNotifications);
}

void MidiBackend::setMaxSysExBytes(int bytes)
{
    maxSysExBytes = std::max(bytes, kMinSysExBytes);
}

void MidiBackend::setIgnoredTypes(bool clock, bool activeSense)
{
    ignoreClock = clock;
    ignoreActiveSense = activeSense;
}

void MidiBackend::setNotificationCallback(const MidiNotificationCallback& cb)
{
    auto lock = eacp::Threads::ScopedLock(notificationMutex);
    notificationCallback = cb;
}

void MidiBackend::notifyHost(MidiNotification notification)
{
    auto callback = MidiNotificationCallback {};

    {
        auto lock = eacp::Threads::ScopedLock(notificationMutex);

        if (pendingNotifications.size() < kMaxPendingNotifications)
            pendingNotifications.add(notification);

        callback = notificationCallback;
    }

    if (callback)
        callback(notification);
}

Vector<MidiNotification> MidiBackend::takeNotifications()
{
    auto lock = eacp::Threads::ScopedLock(notificationMutex);

    auto taken = pendingNotifications;
    pendingNotifications.clear();

    return taken;
}

} // namespace MakeASound
