// DeviceLossPolicy::StopAndReport on miniaudio's null backend: a loss is raised
// through the backend's own notification entry point, and is reported once, by
// whoever sees it first, with nothing re-opened after it.

#include <MakeASound/MakeASound.h>
#include <MakeASound/Common/Clock.h>
#include <MakeASound/MiniAudio/MiniAudioDeviceManager.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <chrono>
#include <thread>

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
