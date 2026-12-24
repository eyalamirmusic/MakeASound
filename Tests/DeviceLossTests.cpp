// DeviceLossPolicy::StopAndReport on miniaudio's null backend: a loss is raised
// through the backend's own notification entry point, and is reported once, by
// whoever sees it first, with nothing re-opened after it.

#include <MakeASound/MakeASound.h>
#include <MakeASound/Common/Clock.h>
#include <MakeASound/MiniAudio/MiniAudioDeviceManager.h>

#include "BoundedRun.h"

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

namespace MakeASound
{
struct DeviceLossTestAccess
{
    static void loseDevice(DeviceManager& manager)
    {
        manager.pimpl->onNotification(ma_device_notification_type_stopped);
    }
};
} // namespace MakeASound

namespace DeviceLossTests
{
using namespace nano;
using namespace MakeASound;

namespace
{
constexpr auto kTimeoutMs = 5000;

template <typename Predicate>
bool waitFor(Predicate reached)
{
    auto start = std::chrono::steady_clock::now();

    while (!reached())
    {
        if (millisecondsSince(start) > kTimeoutMs)
            return false;

        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    return true;
}

StreamConfig makeOutputConfig(DeviceLossPolicy policy)
{
    auto config = StreamConfig {};
    config.output = StreamParameters::forSystemDefault(2);
    config.sampleRate = 48000;
    config.maxBlockSize = 256;
    config.lossPolicy = policy;

    return config;
}

struct NullStream
{
    NullStream()
    {
        backend.setBackend(Backend::Null);
        backend.callback = [this](AudioCallbackInfo&)
        {
            ++blocks;
            waitFor([this] { return !blocked; });
        };

        backend.setNotificationCallback(
            [this](DeviceNotification notification)
            {
                if (notification == DeviceNotification::DeviceLost)
                    ++losses;
                else if (notification == DeviceNotification::Stopped)
                    ++stops;
                else if (notification == DeviceNotification::Started)
                    ++starts;
            });
    }

    ~NullStream() { blocked = false; }

    Error start(DeviceLossPolicy policy)
    {
        backend.stop();
        return backend.start(makeOutputConfig(policy));
    }

    void loseDevice()
    {
        backend.onNotification(ma_device_notification_type_stopped);
    }

    // getStreamSampleRate() is 0 once no device is open.
    bool waitUntilClosed()
    {
        return waitFor([this] { return backend.getStreamSampleRate() == 0; });
    }

    std::atomic<int> blocks {0};
    std::atomic<bool> blocked {false};
    std::atomic<int> losses {0};
    std::atomic<int> stops {0};
    std::atomic<int> starts {0};

    MiniAudio::DeviceManager backend;
};

auto tOnce = test("DeviceLoss/isReportedOnceAndNothingReopens") = []
{
    auto stream = NullStream {};
    check(stream.start(DeviceLossPolicy::StopAndReport) == Error::NoError);
    check(stream.backend.isRunning());

    stream.loseDevice();
    check(!stream.backend.isRunning());
    check(stream.backend.getLastError() == Error::DEVICE_DISCONNECT);

    stream.loseDevice();
    check(stream.waitUntilClosed());
    stream.loseDevice();

    auto blocks = stream.blocks.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(700));

    check(stream.losses == 1);
    check(stream.stops == 0);
    check(stream.blocks == blocks);
    check(!stream.backend.isRunning());

    auto drained = stream.backend.takeNotifications();
    auto queued = 0;

    for (auto notification: drained)
        if (notification == DeviceNotification::DeviceLost)
            ++queued;

    check(queued == 1);
};

auto tConcurrent = test("DeviceLoss/isReportedOnceFromManyThreads") = []
{
    auto stream = NullStream {};
    check(stream.start(DeviceLossPolicy::StopAndReport) == Error::NoError);

    {
        auto lose = [&stream]
        {
            for (auto i = 0; i < 200; ++i)
                stream.loseDevice();
        };

        auto first = eacp::Threads::Thread(lose);
        auto second = eacp::Threads::Thread(lose);
        auto third = eacp::Threads::Thread(lose);
    }

    check(stream.waitUntilClosed());
    check(stream.losses == 1);
};

auto tRestart = test("DeviceLoss/aRestartedStreamIsWatchedAfresh") = []
{
    auto stream = NullStream {};
    check(stream.start(DeviceLossPolicy::StopAndReport) == Error::NoError);
    stream.loseDevice();

    // Without waiting for the lost device to be closed.
    check(stream.start(DeviceLossPolicy::StopAndReport) == Error::NoError);
    check(stream.backend.getLastError() == Error::NoError);

    auto blocks = stream.blocks.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    check(stream.backend.isRunning());
    check(stream.blocks > blocks);
    check(stream.losses == 1);

    stream.loseDevice();
    check(stream.waitUntilClosed());
    check(stream.losses == 2);
};

constexpr auto kRestartRounds = 40;
constexpr auto kRestartLimit = std::chrono::seconds(30);

struct RestartReport
{
    std::atomic<int> losses {0};
    std::atomic<int> failedStarts {0};
    std::atomic<int> silentStreams {0};
    std::atomic<int> callbacksDestroyedWhileRunning {0};
};

using SharedReport = std::shared_ptr<RestartReport>;

struct CallbackUse
{
    std::atomic<bool> running {false};
    SharedReport report;
};

struct CallbackLifetime
{
    ~CallbackLifetime()
    {
        if (use->running)
            ++use->report->callbacksDestroyedWhileRunning;
    }

    std::shared_ptr<CallbackUse> use;
};

// Long enough in each block for a restart to land inside one.
Callback makeSlowCallback(const std::shared_ptr<CallbackUse>& use)
{
    auto lifetime = std::make_shared<CallbackLifetime>();
    lifetime->use = use;

    return [lifetime](AudioCallbackInfo&)
    {
        auto current = lifetime->use;

        current->running = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        current->running = false;
    };
}

void countLosses(DeviceManager& manager, const SharedReport& report)
{
    manager.setNotificationCallback(
        [report](DeviceNotification notification)
        {
            if (notification == DeviceNotification::DeviceLost)
                ++report->losses;
        });
}

void waitForLoss(const RestartReport& report, int count)
{
    while (report.losses < count)
        std::this_thread::yield();
}

Error startSlowStream(DeviceManager& manager,
                      const SharedReport& report,
                      std::shared_ptr<CallbackUse>& use)
{
    use = std::make_shared<CallbackUse>();
    use->report = report;

    return manager.start(makeOutputConfig(DeviceLossPolicy::StopAndReport),
                         makeSlowCallback(use));
}

void restartOnEveryLoss(const SharedReport& report)
{
    auto manager = DeviceManager {};
    manager.setBackend(Backend::Null);
    countLosses(manager, report);

    auto use = std::shared_ptr<CallbackUse> {};
    startSlowStream(manager, report, use);

    for (auto round = 1; round <= kRestartRounds; ++round)
    {
        if (!waitFor([&] { return use->running.load(); }))
            ++report->silentStreams;

        auto systemThread =
            std::thread([&manager] { DeviceLossTestAccess::loseDevice(manager); });

        waitForLoss(*report, round);

        if (startSlowStream(manager, report, use) != Error::NoError)
            ++report->failedStarts;

        systemThread.join();
    }
}

auto tRestartRace = test("DeviceLoss/startsAgainWhileTheLostStreamIsClosing") = []
{
    auto report = std::make_shared<RestartReport>();

    check(Tests::finishesWithin(kRestartLimit,
                                [report] { restartOnEveryLoss(report); }));
    check(report->callbacksDestroyedWhileRunning == 0);
    check(report->failedStarts == 0);
    check(report->silentStreams == 0);
    check(report->losses == kRestartRounds);
};

void restartBackendOnEveryLoss(const SharedReport& report)
{
    auto blocks = std::atomic<int> {0};
    auto backend = MiniAudio::DeviceManager {};
    backend.setBackend(Backend::Null);
    backend.callback = [&blocks](AudioCallbackInfo&) { ++blocks; };
    backend.setNotificationCallback(
        [report](DeviceNotification notification)
        {
            if (notification == DeviceNotification::DeviceLost)
                ++report->losses;
        });

    auto config = makeOutputConfig(DeviceLossPolicy::StopAndReport);
    backend.start(config);

    for (auto round = 1; round <= kRestartRounds; ++round)
    {
        auto blocksBefore = blocks.load();

        if (!waitFor([&] { return blocks > blocksBefore; }))
            ++report->silentStreams;

        auto systemThread = std::thread(
            [&backend]
            { backend.onNotification(ma_device_notification_type_stopped); });

        waitForLoss(*report, round);

        if (backend.start(config) != Error::NoError)
            ++report->failedStarts;

        systemThread.join();
    }
}

auto tBackendRestart = test("DeviceLoss/theBackendClosesTheLostDeviceItself") = []
{
    auto report = std::make_shared<RestartReport>();

    check(Tests::finishesWithin(kRestartLimit,
                                [report] { restartBackendOnEveryLoss(report); }));
    check(report->failedStarts == 0);
    check(report->silentStreams == 0);
    check(report->losses == kRestartRounds);
};

void stopOrDestroyOnEveryLoss(const SharedReport& report)
{
    for (auto round = 1; round <= kRestartRounds; ++round)
    {
        auto manager = DeviceManager {};
        manager.setBackend(Backend::Null);
        countLosses(manager, report);

        auto use = std::shared_ptr<CallbackUse> {};

        if (startSlowStream(manager, report, use) != Error::NoError)
            ++report->failedStarts;

        if (!waitFor([&] { return use->running.load(); }))
            ++report->silentStreams;

        auto systemThread =
            std::thread([&manager] { DeviceLossTestAccess::loseDevice(manager); });

        waitForLoss(*report, round);

        if (round % 2 == 0)
            manager.stop();

        systemThread.join();
    }
}

auto tStopRace = test("DeviceLoss/stopsOrIsDestroyedWhileClosing") = []
{
    auto report = std::make_shared<RestartReport>();

    check(Tests::finishesWithin(kRestartLimit,
                                [report] { stopOrDestroyOnEveryLoss(report); }));
    check(report->callbacksDestroyedWhileRunning == 0);
    check(report->failedStarts == 0);
    check(report->silentStreams == 0);
    check(report->losses == kRestartRounds);
};

struct InsideReport
{
    std::atomic<bool> called {false};
    std::atomic<Error> start {Error::NoError};
    std::atomic<Error> setConfig {Error::NoError};
    std::atomic<Error> afterwards {Error::SYSTEM_ERROR};
    std::atomic<bool> stayedLost {false};
};

void startInsideTheLossCallback(InsideReport& report)
{
    auto config = makeOutputConfig(DeviceLossPolicy::StopAndReport);
    auto silence = [](AudioCallbackInfo&) {};

    auto manager = DeviceManager {};
    manager.setBackend(Backend::Null);
    manager.setNotificationCallback(
        [&](DeviceNotification notification)
        {
            if (notification != DeviceNotification::DeviceLost)
                return;

            report.start = manager.start(config, silence);
            report.setConfig = manager.setConfig(config);
            report.called = true;
        });

    manager.start(config, silence);

    auto systemThread =
        std::thread([&manager] { DeviceLossTestAccess::loseDevice(manager); });
    systemThread.join();

    report.stayedLost =
        !manager.isRunning() && manager.getLastError() == Error::DEVICE_DISCONNECT;
    report.afterwards = manager.start(config, silence);
}

auto tInside = test("DeviceLoss/refusesAStartFromInsideItsOwnCallback") = []
{
    auto report = std::make_shared<InsideReport>();

    check(Tests::finishesWithin(kRestartLimit,
                                [report] { startInsideTheLossCallback(*report); }));
    check(report->called);
    check(report->start == Error::INVALID_USE);
    check(report->setConfig == Error::INVALID_USE);
    check(report->stayedLost);
    check(report->afterwards == Error::NoError);
};

auto tSilent = test("DeviceLoss/aDeviceThatStopsCallingIsLost") = []
{
    auto stream = NullStream {};
    check(stream.start(DeviceLossPolicy::StopAndReport) == Error::NoError);
    check(waitFor([&] { return stream.blocks > 0; }));

    stream.blocked = true;
    check(waitFor(
        [&] { return stream.backend.getLastError() == Error::DEVICE_DISCONNECT; }));
    stream.blocked = false;

    check(stream.waitUntilClosed());
    check(waitFor([&] { return stream.losses == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    check(stream.losses == 1);
    check(stream.stops == 0);
};

auto tHostStop = test("DeviceLoss/theHostsOwnStopIsNotALoss") = []
{
    auto stream = NullStream {};
    check(stream.start(DeviceLossPolicy::StopAndReport) == Error::NoError);
    stream.backend.stop();
    stream.loseDevice();

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    check(stream.losses == 0);
};

auto tDefaultRecovers = test("DeviceLoss/recoversByDefaultAsBefore") = []
{
    check(StreamConfig {}.lossPolicy == DeviceLossPolicy::Recover);

    auto stream = NullStream {};
    check(stream.start(DeviceLossPolicy::Recover) == Error::NoError);
    check(waitFor([&] { return stream.starts == 1; }));

    stream.loseDevice();

    check(waitFor([&] { return stream.starts == 2 && stream.backend.isRunning(); }));
    check(stream.stops == 1);
    check(stream.losses == 0);
};

auto tNoFallback = test("DeviceLoss/opensNoOtherDeviceForAMissingOne") = []
{
    auto manager = DeviceManager {};
    manager.setBackend(Backend::Null);

    auto config = makeOutputConfig(DeviceLossPolicy::StopAndReport);
    auto missing = DeviceInfo {};
    missing.id = 1000;
    missing.name = "Unplugged";
    missing.outputChannels = 2;
    config.output = StreamParameters(missing, false);

    auto silence = [](AudioCallbackInfo&) {};
    check(manager.start(config, silence) == Error::NO_DEVICES_FOUND);
    check(!manager.isRunning());

    config.lossPolicy = DeviceLossPolicy::Recover;
    check(manager.start(config, silence) == Error::NoError);
};

auto tVoice = test("DeviceLoss/doesNotCombineWithVoiceProcessing") = []
{
    auto config = makeOutputConfig(DeviceLossPolicy::StopAndReport);
    config.output = StreamParameters {};
    config.input = StreamParameters {};
    config.voiceProcessing.enabled = true;

    check(validateVoiceProcessingConfig(config) == Error::NOT_SUPPORTED);
};

auto tNotSerialized = test("DeviceLoss/leavesSavedConfigsAsTheyWere") = []
{
    check(Miro::toJSONString(makeOutputConfig(DeviceLossPolicy::StopAndReport))
          == Miro::toJSONString(makeOutputConfig(DeviceLossPolicy::Recover)));
};
} // namespace
} // namespace DeviceLossTests
