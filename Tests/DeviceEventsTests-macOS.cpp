// Real Core Audio events, from an aggregate device made private to this process: no
// other app sees it, it never becomes a default, and it goes with the process if a
// case dies. Everything plays silence. Skipped on a machine without an output.

#include <MakeASound/MakeASound.h>
#include <MakeASound/Common/Clock.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Apple/CFRef.h>
#include <eacp/Core/Threads/Mutex.h>

#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace DeviceEventsTests
{
using namespace nano;
using namespace MakeASound;
using Changes = Vector<DeviceChange>;

namespace
{
constexpr auto kTimeoutMs = 10000;

template <typename Predicate>
bool waitFor(Predicate reached)
{
    auto start = std::chrono::steady_clock::now();

    while (!reached())
    {
        if (millisecondsSince(start) > kTimeoutMs)
            return false;

        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    return true;
}

eacp::CFRef<CFStringRef> makeString(const std::string& text)
{
    return {CFStringCreateWithCString(nullptr, text.c_str(), kCFStringEncodingUTF8)};
}

class PrivateAggregate
{
public:
    explicit PrivateAggregate(const std::string& memberUid)
        : uid("makeasound-test-" + std::to_string(getpid()) + "-"
              + std::to_string(steadyNowUs()))
    {
        auto uidString = makeString(uid);
        auto memberString = makeString(memberUid);

        const void* memberKeys[] = {CFSTR(kAudioSubDeviceUIDKey)};
        const void* memberValues[] = {memberString.get()};
        auto member = makeDictionary(memberKeys, memberValues, 1);

        const void* memberList[] = {member.get()};
        auto members = eacp::CFRef<CFArrayRef> {
            CFArrayCreate(nullptr, memberList, 1, &kCFTypeArrayCallBacks)};

        const void* keys[] = {CFSTR(kAudioAggregateDeviceUIDKey),
                              CFSTR(kAudioAggregateDeviceNameKey),
                              CFSTR(kAudioAggregateDeviceIsPrivateKey),
                              CFSTR(kAudioAggregateDeviceSubDeviceListKey)};
        const void* values[] = {
            uidString.get(), uidString.get(), kCFBooleanTrue, members.get()};
        auto description = makeDictionary(keys, values, 4);

        if (AudioHardwareCreateAggregateDevice(description.get(), &id) != noErr)
            id = kAudioObjectUnknown;
    }

    ~PrivateAggregate() { destroy(); }

    PrivateAggregate(const PrivateAggregate&) = delete;
    PrivateAggregate& operator=(const PrivateAggregate&) = delete;

    void destroy()
    {
        if (exists())
            AudioHardwareDestroyAggregateDevice(id);

        id = kAudioObjectUnknown;
    }

    bool exists() const { return id != kAudioObjectUnknown; }

    const std::string uid;

private:
    static eacp::CFRef<CFDictionaryRef>
        makeDictionary(const void** keys, const void** values, CFIndex count)
    {
        return {CFDictionaryCreate(nullptr,
                                   keys,
                                   values,
                                   count,
                                   &kCFTypeDictionaryKeyCallBacks,
                                   &kCFTypeDictionaryValueCallBacks)};
    }

    AudioObjectID id = kAudioObjectUnknown;
};

std::string findOutputUid(const DeviceManager& manager)
{
    for (const auto& endpoint: manager.getEndpoints())
        if (!endpoint.id.input && endpoint.isDefault)
            return endpoint.id.value;

    return {};
}

EndpointId makeOutputId(const std::string& uid)
{
    auto id = EndpointId {};
    id.backend = Backend::CoreAudio;
    id.value = uid;

    return id;
}

struct ChangeLog
{
    void add(const Changes& changes)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);

        for (const auto& change: changes)
            heard.add(change);
    }

    int count(DeviceChange::Type type, const EndpointId& id)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        auto found = 0;

        for (const auto& change: heard)
            if (change.type == type && change.endpoint.id == id)
                ++found;

        return found;
    }

    eacp::Threads::Mutex mutex;
    Changes heard;
};

auto tEvents = test("DeviceEvents/reportsARealDeviceComingAndGoing") = []
{
    auto manager = DeviceManager {};
    auto memberUid = findOutputUid(manager);

    if (memberUid.empty())
        return;

    auto log = ChangeLog {};
    auto watcher = DeviceWatcher {};
    check(watcher.start([&log](const Changes& changes) { log.add(changes); })
          == Error::NoError);

    auto aggregate = PrivateAggregate(memberUid);

    if (!aggregate.exists())
    {
        std::printf("no aggregate device could be made here\n");
        return;
    }

    auto id = makeOutputId(aggregate.uid);

    check(waitFor([&]
                  { return log.count(DeviceChange::Type::EndpointAdded, id) > 0; }));

    aggregate.destroy();

    check(waitFor(
        [&] { return log.count(DeviceChange::Type::EndpointRemoved, id) > 0; }));

    watcher.stop();

    check(log.count(DeviceChange::Type::EndpointAdded, id) == 1);
    check(log.count(DeviceChange::Type::EndpointRemoved, id) == 1);
    check(log.count(DeviceChange::Type::DefaultChanged, id) == 0);
};

auto tLoss = test("DeviceEvents/reportsARealDeviceLostUnderAStream") = []
{
    auto blocks = std::atomic<int> {0};
    auto losses = std::atomic<int> {0};
    auto stops = std::atomic<int> {0};

    auto manager = DeviceManager {};
    auto memberUid = findOutputUid(manager);

    if (memberUid.empty())
        return;

    auto aggregate = PrivateAggregate(memberUid);

    if (!aggregate.exists())
        return;

    auto id = makeOutputId(aggregate.uid);

    auto isListed = [&]
    {
        for (const auto& endpoint: manager.getEndpoints())
            if (endpoint.id == id)
                return true;

        return false;
    };

    check(waitFor(isListed));

    manager.setNotificationCallback(
        [&](DeviceNotification notification)
        {
            if (notification == DeviceNotification::DeviceLost)
                ++losses;
            else if (notification == DeviceNotification::Stopped)
                ++stops;
        });

    auto config = StreamConfig {};
    config.output = StreamParameters::forEndpoint(id, 2);
    config.sampleRate = 48000;
    config.maxBlockSize = 512;
    config.lossPolicy = DeviceLossPolicy::StopAndReport;

    check(manager.start(config, [&](AudioCallbackInfo&) { ++blocks; })
          == Error::NoError);
    check(waitFor([&] { return blocks > 5; }));
    check(losses == 0);

    auto destroyedAt = std::chrono::steady_clock::now();
    aggregate.destroy();

    check(waitFor([&] { return losses == 1; }));
    std::printf("lost after %lld ms\n",
                static_cast<long long>(millisecondsSince(destroyedAt)));

    check(waitFor([&] { return manager.getStreamSampleRate() == 0; }));
    auto blocksAtLoss = blocks.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(700));

    check(losses == 1);
    check(stops == 0);
    check(blocks == blocksAtLoss);
    check(!manager.isRunning());
    check(manager.getLastError() == Error::DEVICE_DISCONNECT);
    check(manager.start(config, [](AudioCallbackInfo&) {})
          == Error::NO_DEVICES_FOUND);
};
} // namespace
} // namespace DeviceEventsTests
