// The voice-processing backend's interruption handling, driven through its platform
// event entry point, onPlatformEvent, with no unit open: nothing here touches a
// device, so it runs on a headless runner too.

#include <MakeASound/VoiceIO/VoiceIODeviceManager.h>
#include <MakeASound/Common/Clock.h>

#include <NanoTest/NanoTest.h>

#include <initializer_list>

namespace MakeASound::VoiceIO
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
} // namespace MakeASound::VoiceIO

namespace VoiceIONotificationTests
{
using namespace nano;
using MakeASound::DeviceNotification;
using MakeASound::VoiceIO::PlatformEvent;
using Access = MakeASound::VoiceIO::DeviceManagerTestAccess;
using Notifications = MakeASound::Vector<DeviceNotification>;

namespace
{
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

struct RunningBackend
{
    RunningBackend()
    {
        Access::pretendRunning(backend);
        backend.notify = [this](DeviceNotification n) { heard.add(n); };
    }

    MakeASound::VoiceIO::DeviceManager backend;
    Notifications heard;
};

auto tInterruptionWaits = test("VoiceIO/anInterruptionStopsTheStreamAndWaits") = []
{
    auto running = RunningBackend {};

    running.backend.onPlatformEvent(PlatformEvent::InterruptionBegan);

    check(!running.backend.isRunning());
    check(!Access::takeRecoveryRequest(running.backend));

    Access::pretendStalled(running.backend);
    check(!Access::isStarved(running.backend));

    check(sameAs(running.heard, {DeviceNotification::InterruptionBegan}));
};

auto tResumeRecovers =
    test("VoiceIO/anInterruptionThatShouldResumeReopensTheStream") = []
{
    auto running = RunningBackend {};

    running.backend.onPlatformEvent(PlatformEvent::InterruptionBegan);
    running.backend.onPlatformEvent(PlatformEvent::InterruptionEndedShouldResume);

    check(Access::takeRecoveryRequest(running.backend));
    check(sameAs(running.heard,
                 {DeviceNotification::InterruptionBegan,
                  DeviceNotification::InterruptionEndedShouldResume}));
};

auto tEndedLeavesItToTheHost =
    test("VoiceIO/anInterruptionEndedWithoutResumeLeavesTheRestartToTheHost") = []
{
    auto running = RunningBackend {};

    running.backend.onPlatformEvent(PlatformEvent::InterruptionBegan);
    running.backend.onPlatformEvent(PlatformEvent::InterruptionEnded);

    check(!Access::takeRecoveryRequest(running.backend));

    Access::pretendStalled(running.backend);
    check(!Access::isStarved(running.backend));

    check(sameAs(running.heard,
                 {DeviceNotification::InterruptionBegan,
                  DeviceNotification::InterruptionEnded}));
};
} // namespace
} // namespace VoiceIONotificationTests
