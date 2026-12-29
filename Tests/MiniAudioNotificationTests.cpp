// The notification callback is installed from the host's thread and invoked from
// whichever OS thread raised the notification (a Core Audio property listener,
// miniaudio's own worker, the recovery thread). These cases drive the backend's real
// notification entry point, onNotification, the way the allocation suites drive
// onCallback: no device has to exist, so they run on a headless runner too.

#include <MakeASound/MakeASound.h>
#include <MakeASound/Devices/DeviceNotifications.h>
#include <MakeASound/MiniAudio/MiniAudioDeviceManager.h>

#include <NanoTest/NanoTest.h>

#include <MakeASound/Common/Clock.h>

#include <eacp/Core/Threads/Thread.h>

#include <array>
#include <atomic>
#include <initializer_list>

// What the interruption cases need from a backend that has no device: a stream that
// looks started, a stalled clock, and whether recovery was asked for.
namespace MakeASound::MiniAudio
{
struct DeviceManagerTestAccess
{
    static void pretendRunning(DeviceManager& manager)
    {
        manager.shouldRun = true;
        manager.streamRunning = true;
        manager.lastCallbackUs = steadyNowUs();
    }

    static void pretendStalled(DeviceManager& manager)
    {
        manager.lastCallbackUs = steadyNowUs() - std::int64_t {5000000};
    }

    static bool isStarved(const DeviceManager& manager)
    {
        return manager.isStarved();
    }

    static bool takeRecoveryRequest(DeviceManager& manager)
    {
        auto lock = eacp::Threads::ScopedLock(manager.recoveryMutex);
        auto requested = manager.recoveryRequested;
        manager.recoveryRequested = false;
        return requested;
    }
};
} // namespace MakeASound::MiniAudio

namespace MiniAudioNotificationTests
{
using namespace nano;
using MakeASound::DeviceNotification;
using MakeASound::DeviceNotifications;
using MakeASound::NotificationCallback;
using Backend = MakeASound::MiniAudio::DeviceManager;

namespace
{
// Under the 64 the queue holds, so every notification of a burst is still there
// when the burst is drained.
constexpr auto kBurst = 32;
constexpr auto kBursts = 400;

// Wired the way DeviceManager wires its backends.
void connect(Backend& backend, DeviceNotifications& notifications)
{
    backend.notify = [&notifications](DeviceNotification notification)
    { notifications.notify(notification); };
}

// Rerouted, because a Stopped would hand the recovery worker a device to re-open.
void raise(Backend& backend)
{
    backend.onNotification(ma_device_notification_type_rerouted);
}

bool allRerouted(const MakeASound::Vector<DeviceNotification>& notifications)
{
    for (auto notification: notifications)
        if (notification != DeviceNotification::Rerouted)
            return false;

    return true;
}

// Bigger than any std::function's inline buffer, so every install allocates and
// every replacement frees: a reader racing the swap touches freed memory, not a
// stale but intact copy.
NotificationCallback makeCounter(std::atomic<int>& count)
{
    auto padding = std::array<char, 128> {};

    return [&count, padding](DeviceNotification)
    {
        if (padding[0] == 0)
            ++count;
    };
}

auto tSwapWhileNotifying =
    test("DeviceManager/swapsTheNotificationCallbackWhileOneIsDelivered") = []
{
    auto notifications = DeviceNotifications {};
    auto backend = Backend {};
    backend.autoRecover = false;
    connect(backend, notifications);

    auto swapped = std::atomic<int> {0};
    auto finished = std::atomic<bool> {false};

    // The host's thread, setting and clearing the callback as fast as it can.
    auto swapper = eacp::Threads::Thread(
        [&]
        {
            while (!finished)
            {
                notifications.setCallback(makeCounter(swapped));
                notifications.setCallback({});
            }
        });

    auto allQueued = true;

    for (auto burst = 0; burst < kBursts; ++burst)
    {
        for (auto i = 0; i < kBurst; ++i)
            raise(backend);

        auto drained = notifications.take();
        allQueued = allQueued && drained.size() == kBurst && allRerouted(drained);
    }

    finished = true;
    swapper.join();

    // The queue never depended on the callback: every notification was there.
    check(allQueued);

    // Whatever the swapper left installed, a callback set now hears every
    // notification raised after it, and the queue still gets each one too.
    auto counted = std::atomic<int> {0};
    notifications.setCallback(makeCounter(counted));

    for (auto i = 0; i < kBurst; ++i)
        raise(backend);

    check(counted == kBurst);
    check(notifications.take().size() == kBurst);

    // Cleared, it hears nothing more, and the queue is unaffected.
    notifications.setCallback({});

    for (auto i = 0; i < kBurst; ++i)
        raise(backend);

    check(counted == kBurst);
    check(notifications.take().size() == kBurst);
};

auto tCallbackCanReenter =
    test("DeviceManager/notificationCallbackMayCallBackIntoTheManager") = []
{
    // Nothing is held while the host's callback runs, so it may replace itself or
    // drain the queue from inside: neither deadlocks.
    auto notifications = DeviceNotifications {};
    auto backend = Backend {};
    backend.autoRecover = false;
    connect(backend, notifications);

    auto calls = 0;
    auto drainedInside = 0;

    notifications.setCallback(
        [&](DeviceNotification)
        {
            ++calls;
            drainedInside += notifications.take().size();
            notifications.setCallback({});
        });

    raise(backend);
    raise(backend);

    check(calls == 1);
    check(drainedInside == 1);
    check(notifications.take().size() == 1);
};

using Access = MakeASound::MiniAudio::DeviceManagerTestAccess;
using Notifications = MakeASound::Vector<DeviceNotification>;

bool sameAs(const Notifications& heard,
            std::initializer_list<DeviceNotification> want)
{
    if (heard.size() != static_cast<int>(want.size()))
        return false;

    auto i = 0;

    for (auto notification: want)
        if (heard[i++] != notification)
            return false;

    return true;
}

// A started stream with auto-recover on, whose callback records what it hears.
struct RunningBackend
{
    RunningBackend()
    {
        connect(backend, notifications);
        Access::pretendRunning(backend);
        notifications.setCallback([this](DeviceNotification n) { heard.add(n); });
    }

    DeviceNotifications notifications;
    Backend backend;
    Notifications heard;
};

auto tInterruptionStops =
    test("DeviceManager/anInterruptedStreamReportsItselfNotRunning") = []
{
    auto running = RunningBackend {};
    check(running.backend.isRunning());

    running.backend.onInterruption(true, false);

    check(!running.backend.isRunning());
};

auto tInterruptionWaits =
    test("DeviceManager/anInterruptionNeitherRecoversNorStarves") = []
{
    auto running = RunningBackend {};

    running.backend.onInterruption(true, false);
    check(!Access::takeRecoveryRequest(running.backend));

    // The device stopping under the interruption is part of it, not a death.
    running.backend.onNotification(ma_device_notification_type_stopped);
    check(!Access::takeRecoveryRequest(running.backend));

    Access::pretendStalled(running.backend);
    check(!Access::isStarved(running.backend));

    check(sameAs(running.heard, {DeviceNotification::InterruptionBegan}));
};

auto tResumeRecovers =
    test("DeviceManager/anInterruptionThatShouldResumeReopensTheStream") = []
{
    auto running = RunningBackend {};

    running.backend.onInterruption(true, false);
    running.backend.onInterruption(false, true);

    check(Access::takeRecoveryRequest(running.backend));

    auto expected = {DeviceNotification::InterruptionBegan,
                     DeviceNotification::InterruptionEndedShouldResume};

    check(sameAs(running.heard, expected));
    check(sameAs(running.notifications.take(), expected));
};

auto tResumeNeedsAutoRecover =
    test("DeviceManager/aResumedInterruptionReopensOnlyWhatShouldRun") = []
{
    auto running = RunningBackend {};
    running.backend.autoRecover = false;

    running.backend.onInterruption(true, false);
    running.backend.onInterruption(false, true);
    check(!Access::takeRecoveryRequest(running.backend));

    auto stopped = RunningBackend {};
    stopped.backend.stop();

    stopped.backend.onInterruption(true, false);
    stopped.backend.onInterruption(false, true);
    check(!Access::takeRecoveryRequest(stopped.backend));

    // Nor is the host told: a voice-processing stream reports its own.
    check(stopped.heard.empty());
    check(stopped.notifications.take().empty());
};

auto tEndedLeavesItToTheHost = test(
    "DeviceManager/anInterruptionEndedWithoutResumeLeavesTheRestartToTheHost") = []
{
    auto running = RunningBackend {};

    running.backend.onInterruption(true, false);
    running.backend.onInterruption(false, false);

    check(!Access::takeRecoveryRequest(running.backend));
    check(!running.backend.isRunning());

    // Nor does the watchdog restart it behind the host's back.
    Access::pretendStalled(running.backend);
    check(!Access::isStarved(running.backend));

    auto expected = {DeviceNotification::InterruptionBegan,
                     DeviceNotification::InterruptionEnded};

    check(sameAs(running.heard, expected));
    check(sameAs(running.notifications.take(), expected));
};

auto tInterruptionsOnce =
    test("DeviceManager/eachInterruptionReachesTheHostOnce") = []
{
    // miniaudio observes the session too; its notifications must not double ours.
    auto running = RunningBackend {};

    running.backend.onInterruption(true, false);
    running.backend.onNotification(ma_device_notification_type_interruption_began);
    running.backend.onNotification(ma_device_notification_type_interruption_ended);
    running.backend.onInterruption(false, true);

    auto expected = {DeviceNotification::InterruptionBegan,
                     DeviceNotification::InterruptionEndedShouldResume};

    check(sameAs(running.heard, expected));
    check(sameAs(running.notifications.take(), expected));
};
} // namespace
} // namespace MiniAudioNotificationTests
