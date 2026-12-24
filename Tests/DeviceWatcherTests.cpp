// DeviceWatcher over a scripted endpoint list: what counts as a change, how bursts
// are collected, and stopping or destroying a watcher around a callback in flight.
// The last cases watch this machine's own devices, where nothing has to change.

#include <MakeASound/MakeASound.h>
#include <MakeASound/Common/Clock.h>
#include <MakeASound/Devices/BurstTimer.h>
#include <MakeASound/Devices/EndpointSource.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

namespace DeviceWatcherTests
{
using namespace nano;
using namespace MakeASound;
using Endpoints = Vector<EndpointInfo>;
using Changes = Vector<DeviceChange>;
using Type = DeviceChange::Type;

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

EndpointInfo makeEndpoint(const std::string& id, bool input, bool isDefault = false)
{
    auto info = EndpointInfo {};
    info.id.backend = Backend::Null;
    info.id.input = input;
    info.id.value = id;
    info.name = id;
    info.isDefault = isDefault;

    return info;
}

DeviceChange makeChange(Type type, const std::string& id, bool input)
{
    auto change = DeviceChange {};
    change.type = type;
    change.endpoint = makeEndpoint(id, input);

    return change;
}

bool sameAs(const Changes& changes, const Changes& expected)
{
    if (changes.size() != expected.size())
        return false;

    for (auto i = 0; i < changes.size(); ++i)
        if (!(changes[i] == expected[i]))
            return false;

    return true;
}

struct FakeDevices
{
    void set(const Endpoints& endpointsToUse)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        endpoints = endpointsToUse;
    }

    void setError(Error errorToUse)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        error = errorToUse;
    }

    void raise()
    {
        auto notify = std::function<void()> {};

        {
            auto lock = eacp::Threads::ScopedLock(mutex);
            notify = onEvent;
        }

        notify();
    }

    eacp::Threads::Mutex mutex;
    Endpoints endpoints;
    Error error = Error::NoError;
    bool hasEvents = true;
    std::function<void()> onEvent = [] {};
    std::atomic<int> reads {0};
    std::atomic<int> alive {0};
};

class FakeSource final : public EndpointSource
{
public:
    explicit FakeSource(FakeDevices& devicesToUse)
        : devices(devicesToUse)
    {
        ++devices.alive;
    }

    ~FakeSource() override { --devices.alive; }

    bool watch(const std::function<void()>& onEvent) override
    {
        auto lock = eacp::Threads::ScopedLock(devices.mutex);
        devices.onEvent = onEvent;

        return devices.hasEvents;
    }

    Error read(Endpoints& endpoints) override
    {
        auto lock = eacp::Threads::ScopedLock(devices.mutex);
        ++devices.reads;
        endpoints = devices.endpoints;

        return devices.error;
    }

private:
    FakeDevices& devices;
};

DeviceWatcher::SourceFactory makeFactory(FakeDevices& devices)
{
    return [&devices]() -> OwningPointer<EndpointSource>
    { return EA::makeOwned<FakeSource>(devices); };
}

struct Recorder
{
    DeviceChangeCallback makeCallback()
    {
        return [this](const Changes& changes)
        {
            auto lock = eacp::Threads::ScopedLock(mutex);

            for (const auto& change: changes)
                heard.add(change);

            ++batches;
        };
    }

    Changes getHeard()
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        return heard;
    }

    eacp::Threads::Mutex mutex;
    Changes heard;
    std::atomic<int> batches {0};
};

const auto speakers = makeEndpoint("speakers", false, true);
const auto microphone = makeEndpoint("microphone", true, true);

auto tDiffSame = test("DeviceWatcher/findsNoChangeInAReorderedList") = []
{
    check(findDeviceChanges({}, {}).empty());
    check(findDeviceChanges({speakers, microphone}, {microphone, speakers}).empty());

    auto renamed = speakers;
    renamed.name = "Speakers (2)";
    check(findDeviceChanges({speakers}, {renamed}).empty());
};

auto tDiffDirections = test("DeviceWatcher/reportsEachDirectionOnItsOwn") = []
{
    auto headsetOut = makeEndpoint("headset", false);
    auto headsetIn = makeEndpoint("headset", true);

    check(sameAs(
        findDeviceChanges({speakers, headsetOut}, {speakers, headsetOut, headsetIn}),
        {makeChange(Type::EndpointAdded, "headset", true)}));

    check(sameAs(
        findDeviceChanges({speakers, headsetOut, headsetIn}, {speakers, headsetIn}),
        {makeChange(Type::EndpointRemoved, "headset", false)}));
};

auto tDiffDefault = test("DeviceWatcher/ordersAReplacedDefaultForMigration") = []
{
    auto changes = findDeviceChanges({speakers, microphone},
                                     {microphone, makeEndpoint("usb", false, true)});

    check(sameAs(changes,
                 {makeChange(Type::EndpointAdded, "usb", false),
                  makeChange(Type::DefaultChanged, "usb", false),
                  makeChange(Type::EndpointRemoved, "speakers", false)}));
};

auto tDiffNoDefault = test("DeviceWatcher/reportsADefaultThatHasNoSuccessor") = []
{
    auto changes = findDeviceChanges({speakers, microphone}, {speakers});

    check(sameAs(changes,
                 {makeChange(Type::DefaultChanged, "", true),
                  makeChange(Type::EndpointRemoved, "microphone", true)}));
    check(!changes[0].endpoint.id.isValid());
    check(changes[0].endpoint.id.backend == Backend::Null);
};

auto tBurst = test("DeviceWatcher/waitsForABurstToPause") = []
{
    auto timer = BurstTimer {};
    check(!timer.isDue(BurstTimer::longestWaitUs * 10));

    timer.add(1000);
    timer.add(51000);
    check(!timer.isDue(1000 + BurstTimer::quietTimeUs));
    check(timer.isDue(51000 + BurstTimer::quietTimeUs));

    timer.clear();
    check(!timer.isPending());
};

auto tEndlessBurst = test("DeviceWatcher/looksDuringABurstThatNeverPauses") = []
{
    auto timer = BurstTimer {};
    auto step = BurstTimer::quietTimeUs / 2;

    for (auto now = std::int64_t {0}; now < BurstTimer::longestWaitUs; now += step)
    {
        timer.add(now);
        check(!timer.isDue(now));
    }

    check(timer.isDue(BurstTimer::longestWaitUs));
};

auto tReports = test("DeviceWatcher/reportsTheDifferenceOncePerBurst") = []
{
    auto devices = FakeDevices {};
    devices.set({speakers});

    auto recorder = Recorder {};
    auto watcher = DeviceWatcher(makeFactory(devices));
    check(watcher.getEndpoints().size() == 1);

    check(watcher.start(recorder.makeCallback()) == Error::NoError);

    devices.set({speakers, microphone});

    for (auto i = 0; i < 50; ++i)
        devices.raise();

    check(waitFor([&] { return recorder.batches == 1; }));
    check(watcher.getEndpoints().size() == 2);

    auto reads = devices.reads.load();
    devices.raise();
    check(waitFor([&] { return devices.reads > reads; }));

    watcher.stop();

    check(recorder.batches == 1);
    check(sameAs(recorder.getHeard(),
                 {makeChange(Type::EndpointAdded, "microphone", true),
                  makeChange(Type::DefaultChanged, "microphone", true)}));
};

auto tBeforeStart = test("DeviceWatcher/keepsChangesMadeWhileStopped") = []
{
    auto devices = FakeDevices {};
    devices.set({speakers});

    auto recorder = Recorder {};
    auto watcher = DeviceWatcher(makeFactory(devices));

    devices.set({});
    devices.raise();
    check(watcher.getEndpoints().size() == 1);

    watcher.start(recorder.makeCallback());
    check(waitFor([&] { return recorder.batches == 1; }));

    watcher.stop();
    devices.set({microphone});
    devices.raise();
    check(watcher.getEndpoints().empty());

    watcher.start(recorder.makeCallback());
    check(waitFor([&] { return recorder.batches == 2; }));

    auto heard = recorder.getHeard();
    check(heard[heard.getLastElementIndex()]
          == makeChange(Type::DefaultChanged, "microphone", true));
};

auto tFailedRead = test("DeviceWatcher/doesNotTakeAFailedReadForAnEmptyMachine") = []
{
    auto devices = FakeDevices {};
    devices.set({speakers});

    auto recorder = Recorder {};
    auto watcher = DeviceWatcher(makeFactory(devices));

    devices.setError(Error::SYSTEM_ERROR);
    devices.set({});
    watcher.start(recorder.makeCallback());

    auto reads = devices.reads.load();
    check(waitFor([&] { return devices.reads >= reads + 2; }));
    check(recorder.batches == 0);

    devices.set({speakers, microphone});
    devices.setError(Error::NoError);

    check(waitFor([&] { return recorder.batches == 1; }));
    check(recorder.getHeard()[0]
          == makeChange(Type::EndpointAdded, "microphone", true));
};

auto tUnsupported = test("DeviceWatcher/refreshesWithoutPlatformEvents") = []
{
    auto devices = FakeDevices {};
    devices.hasEvents = false;

    auto recorder = Recorder {};
    auto watcher = DeviceWatcher(makeFactory(devices));

    check(watcher.start(recorder.makeCallback()) == Error::NOT_SUPPORTED);

    devices.set({speakers});
    watcher.refresh();

    check(waitFor([&] { return recorder.batches == 1; }));
};

auto tStopWaits = test("DeviceWatcher/stopWaitsForACallbackInFlight") = []
{
    auto devices = FakeDevices {};
    auto entered = std::atomic<bool> {false};
    auto release = std::atomic<bool> {false};
    auto finished = std::atomic<bool> {false};
    auto calls = std::atomic<int> {0};

    auto watcher = std::make_unique<DeviceWatcher>(makeFactory(devices));

    watcher->start(
        [&](const Changes&)
        {
            ++calls;
            entered = true;
            waitFor([&] { return release.load(); });
            finished = true;
        });

    devices.set({speakers});
    devices.raise();
    check(waitFor([&] { return entered.load(); }));

    auto stopReturned = std::atomic<bool> {false};
    auto finishedBeforeReturn = std::atomic<bool> {false};

    auto destroyer = eacp::Threads::Thread(
        [&]
        {
            watcher.reset();
            finishedBeforeReturn = finished.load();
            stopReturned = true;
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    check(!stopReturned);

    release = true;
    destroyer.join();

    check(finishedBeforeReturn);
    check(devices.alive == 0);

    // An OS event that was already on its way finds the watcher gone.
    devices.set({});
    devices.raise();
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    check(calls == 1);
};

auto tDestroyInside = test("DeviceWatcher/mayBeDestroyedFromItsOwnCallback") = []
{
    auto devices = FakeDevices {};
    auto calls = std::atomic<int> {0};
    auto watcher = std::make_unique<DeviceWatcher>(makeFactory(devices));

    watcher->start(
        [&](const Changes&)
        {
            watcher.reset();
            ++calls;
        });

    devices.set({speakers});
    devices.raise();

    check(waitFor([&] { return calls == 1 && devices.alive == 0; }));
};

auto tRestartInside = test("DeviceWatcher/mayStopAndRestartFromItsCallback") = []
{
    auto devices = FakeDevices {};
    auto recorder = Recorder {};
    auto watcher = DeviceWatcher(makeFactory(devices));
    auto calls = std::atomic<int> {0};

    watcher.start(
        [&](const Changes&)
        {
            ++calls;
            watcher.stop();
            watcher.start(recorder.makeCallback());
        });

    devices.set({speakers});
    devices.raise();
    check(waitFor([&] { return calls == 1; }));

    devices.set({speakers, microphone});
    devices.raise();
    check(waitFor([&] { return recorder.batches == 1; }));
    check(calls == 1);
};

auto tStopRace = test("DeviceWatcher/neverCallsBackAfterStopReturns") = []
{
    auto devices = FakeDevices {};
    auto finished = std::atomic<bool> {false};

    auto events = eacp::Threads::Thread(
        [&]
        {
            auto plugged = false;

            while (!finished)
            {
                plugged = !plugged;
                devices.set(plugged ? Endpoints {speakers} : Endpoints {});
                devices.raise();
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
        });

    auto lateCalls = std::atomic<int> {0};

    for (auto i = 0; i < 20; ++i)
    {
        auto watching = std::atomic<bool> {true};
        auto watcher = DeviceWatcher(makeFactory(devices));

        watcher.start(
            [&](const Changes&)
            {
                if (!watching)
                    ++lateCalls;
            });

        std::this_thread::sleep_for(std::chrono::milliseconds(i * 7));
        watcher.stop();
        watching = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    finished = true;
    events.join();

    check(lateCalls == 0);
};

bool isWatchedHere(const DeviceManager& manager)
{
    return manager.getBackend() == Backend::CoreAudio
           || manager.getBackend() == Backend::WASAPI;
}

auto tReal = test("DeviceWatcher/startsFromThisMachinesOwnEndpoints") = []
{
    auto manager = DeviceManager {};
    auto watcher = DeviceWatcher {};

    auto watched = watcher.getEndpoints();
    auto listed = manager.getEndpoints();

    // A sound server can add or drop a device between the two.
    if (watched.size() == listed.size())
        check(findDeviceChanges(listed, watched).empty());

    auto error = watcher.start([](const Changes&) {});

    if (isWatchedHere(manager))
        check(error == Error::NoError);
};

auto tRealTeardown = test("DeviceWatcher/registersAndUnregistersRepeatedly") = []
{
    for (auto i = 0; i < 10; ++i)
    {
        auto first = DeviceWatcher {};
        auto second = DeviceWatcher {};

        auto error = first.start([](const Changes&) {});
        check(second.start([](const Changes&) {}) == error);

        first.refresh();
        first.stop();
    }
};
} // namespace
} // namespace DeviceWatcherTests
