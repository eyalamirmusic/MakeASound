// The ASIO backend over a scripted IASIO whose bufferSwitch the cases call by hand:
// no installed driver is loaded.

#include <MakeASound/ASIO/ASIODeviceManager.h>

#include <MakeASound/Common/Clock.h>
#include <MakeASound/MakeASound.h>
#include <MakeASound/MiniAudio/MiniAudioDeviceManager.h>

#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <eacp/Core/Utils/Time.h>

#include "FilesTestHelpers.h"

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace MakeASound
{
struct DeviceBackendTestAccess
{
    static DeviceManager make(EA::OwnedVector<DeviceBackend>&& backends)
    {
        return DeviceManager(std::move(backends));
    }
};
} // namespace MakeASound

namespace ASIODeviceManagerTests
{
using namespace nano;
using MakeASound::AudioCallbackInfo;
using MakeASound::AudioCallbackStatus;
using MakeASound::Backend;
using MakeASound::DeviceInfo;
using MakeASound::DeviceNotification;
using MakeASound::Error;
using MakeASound::StreamConfig;
using MakeASound::StreamParameters;

using AsioManager = MakeASound::ASIO::DeviceManager;
using MakeASound::ASIO::DriverEntry;

namespace
{
constexpr auto quarterScale = std::int32_t {1 << 29};

struct FakeBuffer
{
    bool input = false;
    int channel = 0;
    std::array<std::vector<std::int32_t>, 2> halves;
};

// What the fake drivers answer, and what was done to them.
struct Script
{
    void recordCall() { callingThreads.insert(eacp::Threads::currentThreadId()); }

    FakeBuffer& find(bool input, int channel)
    {
        return *std::find_if(
            buffers.begin(),
            buffers.end(),
            [&](const FakeBuffer& buffer)
            { return buffer.input == input && buffer.channel == channel; });
    }

    void switchTo(int half) const
    {
        callbacks.load()->bufferSwitchTimeInfo(nullptr, half, ASIOTrue);
    }

    long send(long selector, long value = 0) const
    {
        return callbacks.load()->asioMessage(selector, value, nullptr, nullptr);
    }

    void moveRate(double newRate)
    {
        rate = newRate;
        callbacks.load()->sampleRateDidChange(newRate);
    }

    int numInputs = 4;
    int numOutputs = 4;
    long minimumSize = 64;
    long maximumSize = 1024;
    long preferredSize = 256;
    long granularity = -1;
    ASIOSampleType sampleType = ASIOSTInt32LSB;
    std::atomic<double> rate {48000.0};
    bool wantsOutputReady = true;

    bool initSucceeds = true;
    std::atomic<HRESULT> loadResult {S_OK};
    ASIOError channelsResult = ASE_OK;
    ASIOError setRateResult = ASE_OK;
    std::atomic<ASIOError> createResult {ASE_OK};
    ASIOError startResult = ASE_OK;
    bool leavesBuffersNull = false;
    bool announcesOwnRate = false;
    bool resetsOnStart = false;
    std::atomic<long> extraLatency {0};

    // While set, creating a driver waits.
    std::atomic<bool> loadHangs {false};
    std::atomic<int> numLoads {0};
    std::atomic<bool> latencyHangs {false};

    std::vector<FakeBuffer> buffers;
    std::atomic<ASIOCallbacks*> callbacks {nullptr};
    int blockSize = 0;

    std::atomic<bool> streaming {false};
    std::atomic<bool> unplugged {false};

    std::atomic<int> numCreated {0};
    std::atomic<int> numAlive {0};
    std::atomic<int> numRateChanges {0};
    std::atomic<int> numStarts {0};
    std::atomic<int> numStops {0};
    std::atomic<int> numDisposes {0};
    std::atomic<int> numOutputReady {0};
    std::set<std::uint64_t> callingThreads;
};

class FakeDriver final : public IASIO
{
public:
    explicit FakeDriver(Script& scriptToUse)
        : script(scriptToUse)
    {
        ++script.numCreated;
        ++script.numAlive;
    }

    ~FakeDriver() { --script.numAlive; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override
    {
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        script.recordCall();
        auto remaining = --references;

        if (remaining == 0)
            delete this;

        return remaining;
    }

    ASIOBool init(void*) override
    {
        script.recordCall();
        return script.initSucceeds ? ASIOTrue : ASIOFalse;
    }

    void getDriverName(char* name) override { std::snprintf(name, 32, "Fake"); }
    long getDriverVersion() override { return 1; }
    void getErrorMessage(char* text) override { text[0] = '\0'; }

    ASIOError getChannels(long* inputs, long* outputs) override
    {
        *inputs = script.numInputs;
        *outputs = script.numOutputs;
        return script.channelsResult;
    }

    ASIOError getLatencies(long* input, long* output) override
    {
        if (script.buffers.empty())
            return ASE_NotPresent;

        while (script.latencyHangs)
            eacp::Time::sleepMS(1);

        *input = script.blockSize + 10 + script.extraLatency;
        *output = script.blockSize + 20 + script.extraLatency;
        return ASE_OK;
    }

    ASIOError getBufferSize(long* minimum,
                            long* maximum,
                            long* preferred,
                            long* granularity) override
    {
        *minimum = script.minimumSize;
        *maximum = script.maximumSize;
        *preferred = script.preferredSize;
        *granularity = script.granularity;
        return ASE_OK;
    }

    ASIOError canSampleRate(ASIOSampleRate rate) override
    {
        return rate == 44100.0 || rate == 48000.0 ? ASE_OK : ASE_NoClock;
    }

    ASIOError getSampleRate(ASIOSampleRate* rate) override
    {
        *rate = script.rate;
        return ASE_OK;
    }

    ASIOError setSampleRate(ASIOSampleRate rate) override
    {
        script.recordCall();
        ++script.numRateChanges;

        if (script.setRateResult == ASE_OK)
            script.rate = rate;

        return script.setRateResult;
    }

    ASIOError getChannelInfo(ASIOChannelInfo* info) override
    {
        std::snprintf(info->name, sizeof(info->name), "%ld", info->channel);
        info->type = script.sampleType;
        return ASE_OK;
    }

    ASIOError createBuffers(ASIOBufferInfo* infos,
                            long numChannels,
                            long size,
                            ASIOCallbacks* callbacks) override
    {
        script.recordCall();

        if (script.createResult != ASE_OK)
            return script.createResult;

        script.callbacks = callbacks;
        script.blockSize = static_cast<int>(size);
        script.buffers.resize(static_cast<std::size_t>(numChannels));

        for (auto& buffer: script.buffers)
        {
            auto& info = infos[&buffer - script.buffers.data()];
            buffer.input = info.isInput == ASIOTrue;
            buffer.channel = static_cast<int>(info.channelNum);

            for (auto half = 0; half < 2; ++half)
            {
                buffer.halves[half].assign(static_cast<std::size_t>(size), 77);
                info.buffers[half] =
                    script.leavesBuffersNull ? nullptr : buffer.halves[half].data();
            }
        }

        return ASE_OK;
    }

    ASIOError disposeBuffers() override
    {
        script.recordCall();
        ++script.numDisposes;
        script.buffers.clear();
        return ASE_OK;
    }

    ASIOError start() override
    {
        script.recordCall();
        ++script.numStarts;
        script.streaming = script.startResult == ASE_OK;

        if (script.announcesOwnRate)
            script.moveRate(script.rate);

        if (script.resetsOnStart)
            script.send(kAsioResetRequest);

        return script.startResult;
    }

    ASIOError stop() override
    {
        script.recordCall();
        ++script.numStops;
        script.streaming = false;
        return ASE_OK;
    }

    ASIOError outputReady() override
    {
        ++script.numOutputReady;
        return script.wantsOutputReady ? ASE_OK : ASE_NotPresent;
    }

    ASIOError setClockSource(long) override { return ASE_NotPresent; }
    ASIOError controlPanel() override { return ASE_NotPresent; }
    ASIOError future(long, void*) override { return ASE_InvalidParameter; }

    ASIOError getClockSources(ASIOClockSource*, long*) override
    {
        return ASE_NotPresent;
    }

    ASIOError getSamplePosition(ASIOSamples*, ASIOTimeStamp*) override
    {
        return ASE_NotPresent;
    }

private:
    Script& script;
    ULONG references = 1;
};

MakeASound::Vector<DriverEntry> listTwoDrivers()
{
    auto entries = MakeASound::Vector<DriverEntry> {};

    for (auto name: {"First", "Second"})
        entries.add(DriverEntry {.name = name,
                                 .classId = "{12345678-9abc-def0-1234-56789abcdef0}",
                                 .description = name});

    return entries;
}

MakeASound::ASIO::DriverFactory makeFactory(Script& script)
{
    return [&script](const CLSID&, IASIO** driver) -> HRESULT
    {
        script.recordCall();
        ++script.numLoads;

        while (script.loadHangs)
            eacp::Time::sleepMS(1);

        auto result = script.loadResult.load();

        if (SUCCEEDED(result))
            *driver = new FakeDriver {script};

        return result;
    };
}

// Keeps recovery out of the cases that are not about it.
constexpr auto neverRecover =
    MakeASound::ASIO::RecoveryTimings {.watchInterval = {3600000}};

struct Rig
{
    Rig()
    {
        backend.notify = [this](DeviceNotification notification)
        { notifications.push_back(notification); };
    }

    StreamConfig makeConfig(int inputs, int outputs)
    {
        auto device = backend.getDevices()[0];
        auto config = StreamConfig {};
        config.sampleRate = 48000;
        config.maxBlockSize = 128;

        if (inputs > 0)
            config.input = StreamParameters(device, true, inputs);

        if (outputs > 0)
            config.output = StreamParameters(device, false, outputs);

        return config;
    }

    bool isReleased() const
    {
        return script.numAlive == 0 && script.buffers.empty() && !backend.isRunning()
               && backend.getStreamSampleRate() == 0
               && backend.getStreamBlockSize() == 0
               && backend.getStreamLatency() == 0;
    }

    Script script;
    AsioManager backend {listTwoDrivers, makeFactory(script), neverRecover};
    std::vector<DeviceNotification> notifications;
};

auto tIdle = test("ASIOBackend/listingLoadsNoDriver") = []
{
    auto rig = Rig {};
    auto& backend = rig.backend;
    auto devices = backend.getDevices();

    check(devices.size() == 2);
    check(devices[0].name == "First");
    check(devices[1].name == "Second");
    check(devices[1].id == 1);
    check(devices[0].backend == Backend::ASIO);
    check(devices[0].inputChannels == 2);
    check(devices[0].outputChannels == 2);
    check(devices[0].sampleRates.contains(44100));
    check(backend.getDefaultInputDevice().id == backend.getDefaultOutputDevice().id);
    check(backend.getAvailableBackends().size() == 1);
    check(backend.handles(Backend::ASIO));
    check(!backend.handles(Backend::Unknown));
    check(!backend.handles(Backend::WASAPI));
    backend.stop();

    check(rig.script.callingThreads.empty());
    check(rig.script.numCreated == 0);
};

auto tNoDrivers = test("ASIOBackend/unavailableWithNoDriverInstalled") = []
{
    auto script = Script {};
    auto backend = AsioManager {[] { return MakeASound::Vector<DriverEntry> {}; },
                                makeFactory(script)};

    check(backend.getAvailableBackends().empty());
    check(!backend.getDefaultOutputDevice().isValid());
    check(backend.start({}) == Error::NO_DEVICES_FOUND);
};

auto tDuplex = test("ASIOBackend/duplexCarriesSamplesBothWays") = []
{
    auto rig = Rig {};
    auto& script = rig.script;
    auto seen = AudioCallbackInfo {};

    rig.backend.callback = [&](AudioCallbackInfo& info)
    {
        seen = info;

        for (auto sample = 0; sample < info.numSamples; ++sample)
            info.outputChannels[0][sample] = info.inputChannels[1][sample] * 2.f;
    };

    auto config = rig.makeConfig(2, 2);
    config.input->firstChannel = 1;
    config.output->firstChannel = 2;

    check(rig.backend.start(config) == Error::NoError);
    check(rig.backend.isRunning());
    check(script.buffers.size() == 4);
    check(script.find(false, 2).halves[0][5] == 0);

    std::ranges::fill(script.find(true, 2).halves[1], quarterScale);
    script.switchTo(1);

    check(seen.numInputs == 2);
    check(seen.numOutputs == 2);
    check(seen.numSamples == 128);
    check(seen.maxBlockSize == 128);
    check(seen.sampleRate == 48000);
    check(seen.latency == 148);
    check(seen.status == AudioCallbackStatus::OK);
    check(script.find(false, 2).halves[1][5] == 2 * quarterScale);
    check(script.find(false, 3).halves[1][5] == 0);
    check(script.numOutputReady == 2);

    script.callbacks.load()->bufferSwitch(0, ASIOTrue);
    check(seen.streamTime == 128.0 / 48000.0);

    check(rig.backend.getStreamBlockSize() == 128);
    check(rig.backend.getStreamSampleRate() == 48000);
    check(rig.backend.getStreamLatency() == 148);
    check(script.numRateChanges == 0);

    rig.backend.stop();
    check(rig.isReleased());
    check(script.numStops == 1);
    check(script.numDisposes == 1);
    check(script.callingThreads.size() == 1);
    check(!script.callingThreads.contains(eacp::Threads::currentThreadId()));
};

auto tOneSided = test("ASIOBackend/runsWithOnlyOneSide") = []
{
    auto rig = Rig {};
    auto& script = rig.script;
    auto seen = AudioCallbackInfo {};
    script.wantsOutputReady = false;

    rig.backend.callback = [&](AudioCallbackInfo& info) { seen = info; };

    check(rig.backend.start(rig.makeConfig(0, 2)) == Error::NoError);
    script.switchTo(0);
    check(seen.numInputs == 0);
    check(seen.numOutputs == 2);
    check(rig.backend.getStreamLatency() == 148);
    check(script.numOutputReady == 1);

    check(rig.backend.start(rig.makeConfig(1, 0)) == Error::NoError);
    script.switchTo(0);
    check(seen.numInputs == 1);
    check(seen.numOutputs == 0);
    check(rig.backend.getStreamLatency() == 138);

    for (auto request: {kAsioOverload, kAsioResyncRequest})
    {
        check(rig.backend.start(rig.makeConfig(1, 0)) == Error::NoError);
        script.switchTo(0);
        check(seen.status == AudioCallbackStatus::OK);

        check(script.send(request) == 1);
        script.switchTo(1);
        check(seen.status == AudioCallbackStatus::InputOverflow);
    }
};

auto tClamps = test("ASIOBackend/clampsChannelsToTheDrivers") = []
{
    auto rig = Rig {};
    rig.script.numInputs = 0;

    auto config = rig.makeConfig(2, 2);
    config.output->nChannels = 9;
    config.output->firstChannel = 3;

    check(rig.backend.start(config) == Error::NoError);
    check(rig.script.buffers.size() == 4);

    config.output.reset();
    check(rig.backend.start(config) == Error::INVALID_PARAMETER);
    check(rig.isReleased());
};

auto tBlockSizes = test("ASIOBackend/runsAtTheNearestAllowedBlockSize") = []
{
    auto rig = Rig {};
    auto& script = rig.script;
    auto config = rig.makeConfig(0, 2);

    auto openWith = [&](int requested)
    {
        config.maxBlockSize = requested;
        rig.backend.start(config);
        return rig.backend.getStreamBlockSize();
    };

    check(openWith(500) == 512);
    check(openWith(5000) == 1024);
    check(openWith(0) == 256);

    script.granularity = 1;
    check(openWith(480) == 480);

    script.minimumSize = script.maximumSize = script.preferredSize = 128;
    check(openWith(512) == 128);
};

auto tNearestSize = test("ASIO/BlockSizes/nearestIsExactOnAStep") = []
{
    using MakeASound::ASIO::getNearestBlockSize;
    constexpr auto largest = std::numeric_limits<int>::max();

    auto stepped = MakeASound::ASIO::BufferSizes {
        .minimum = 16, .maximum = 2048, .preferred = 480, .granularity = 16};

    check(getNearestBlockSize(stepped, 440) == 448);
    check(getNearestBlockSize(stepped, 0) == 480);
    check(getNearestBlockSize(stepped, 1) == 16);
    check(getNearestBlockSize(stepped, largest) == 2048);
    check(getNearestBlockSize({}, 512) == 0);
    check(getNearestBlockSize({.minimum = 64, .maximum = 256, .granularity = -1}, 96)
          == 128);
    check(getNearestBlockSize({.minimum = 1, .maximum = largest, .granularity = 3},
                              largest - 1)
          == largest);
};

auto tSampleRate = test("ASIOBackend/setsTheRateOnlyWhenItDiffers") = []
{
    auto rig = Rig {};
    auto& script = rig.script;
    auto config = rig.makeConfig(0, 2);

    config.sampleRate = 44100;
    check(rig.backend.start(config) == Error::NoError);
    check(rig.backend.getStreamSampleRate() == 44100);
    check(rig.backend.start(config) == Error::NoError);
    check(script.numRateChanges == 1);

    config.sampleRate = 96000;
    script.setRateResult = ASE_NoClock;
    check(rig.backend.start(config) == Error::INVALID_PARAMETER);
    check(rig.backend.getLastError() == Error::INVALID_PARAMETER);
    check(rig.isReleased());
    check(script.numStarts == 2);
};

auto tMismatch = test("ASIOBackend/refusesDevicesItCannotOpenTogether") = []
{
    auto rig = Rig {};
    auto devices = rig.backend.getDevices();
    auto config = rig.makeConfig(2, 2);

    config.input->device = devices[1];
    check(rig.backend.start(config) == Error::INVALID_PARAMETER);

    config = rig.makeConfig(0, 2);
    config.output->device.backend = Backend::WASAPI;
    check(rig.backend.start(config) == Error::INVALID_DEVICE);

    config.output->device.backend = Backend::ASIO;
    config.output->device.id = 7;
    check(rig.backend.start(config) == Error::INVALID_DEVICE);

    check(rig.script.numCreated == 0);
};

auto tFailures = test("ASIOBackend/everyFailedStageReleasesTheDriver") = []
{
    auto failWith = [](const std::function<void(Script&)>& breakIt, Error expected)
    {
        auto rig = Rig {};
        auto working = Script {};
        breakIt(rig.script);

        check(rig.backend.start(rig.makeConfig(2, 2)) == expected);
        check(rig.isReleased());
        check(rig.script.numStops == 0);

        auto other = AsioManager {listTwoDrivers, makeFactory(working)};
        check(other.start(rig.makeConfig(2, 2)) == Error::NoError);
    };

    failWith([](Script& script) { script.loadResult = REGDB_E_CLASSNOTREG; },
             Error::INVALID_DEVICE);
    failWith([](Script& script) { script.initSucceeds = false; },
             Error::DRIVER_ERROR);
    failWith([](Script& script) { script.channelsResult = ASE_NotPresent; },
             Error::INVALID_DEVICE);
    failWith([](Script& script) { script.sampleType = ASIOSTDSDInt8LSB1; },
             Error::NOT_SUPPORTED);
    failWith([](Script& script)
             { script.minimumSize = script.maximumSize = script.preferredSize = 0; },
             Error::DRIVER_ERROR);
    failWith([](Script& script) { script.createResult = ASE_NoMemory; },
             Error::MEMORY_ERROR);
    failWith([](Script& script) { script.leavesBuffersNull = true; },
             Error::DRIVER_ERROR);
    failWith([](Script& script) { script.startResult = ASE_HWMalfunction; },
             Error::DRIVER_ERROR);
};

auto tStopDuringCallback = test("ASIOBackend/stopWaitsForARunningCallback") = []
{
    auto rig = Rig {};
    auto entered = std::atomic<bool> {false};
    auto finished = std::atomic<bool> {false};
    auto finishedBeforeStopReturned = false;

    rig.backend.callback = [&](AudioCallbackInfo&)
    {
        entered = true;
        eacp::Time::sleepMS(100);
        finished = true;
    };

    check(rig.backend.start(rig.makeConfig(2, 2)) == Error::NoError);

    {
        auto audio = eacp::Threads::Thread {[&] { rig.script.switchTo(0); }};

        while (!entered)
            eacp::Time::sleepMS(1);

        rig.backend.stop();
        finishedBeforeStopReturned = finished;
        audio.join();
    }

    check(finishedBeforeStopReturned);
    check(rig.isReleased());
};

auto tLateCallbacks = test("ASIOBackend/callbacksAfterStopReachNothing") = []
{
    auto rig = Rig {};
    auto numCallbacks = 0;
    rig.backend.callback = [&](AudioCallbackInfo&) { ++numCallbacks; };

    rig.backend.start(rig.makeConfig(2, 2));
    rig.script.switchTo(0);
    rig.backend.stop();

    rig.script.switchTo(1);
    rig.script.callbacks.load()->sampleRateDidChange(44100.0);
    check(rig.script.send(kAsioEngineVersion) == 0);
    check(numCallbacks == 1);
};

auto tRestart = test("ASIOBackend/restartsManyTimes") = []
{
    auto rig = Rig {};
    auto numCallbacks = 0;
    rig.backend.callback = [&](AudioCallbackInfo&) { ++numCallbacks; };

    for (auto run = 0; run < 10; ++run)
    {
        check(rig.backend.start(rig.makeConfig(2, 2)) == Error::NoError);
        rig.script.switchTo(0);
        rig.backend.stop();
        check(rig.isReleased());
    }

    check(numCallbacks == 10);
    check(rig.script.numCreated == 10);
    check(rig.script.numDisposes == 10);
};

auto tSecondStream = test("ASIOBackend/refusesASecondStream") = []
{
    auto first = Rig {};
    auto second = Rig {};

    check(first.backend.start(first.makeConfig(2, 2)) == Error::NoError);
    check(second.backend.start(second.makeConfig(2, 2)) == Error::INVALID_USE);
    check(second.script.numCreated == 0);
    check(first.backend.isRunning());

    first.backend.stop();
    check(second.backend.start(second.makeConfig(2, 2)) == Error::NoError);
};

auto tCapabilities = test("ASIOBackend/openingReplacesProvisionalCapabilities") = []
{
    auto rig = Rig {};
    auto config = rig.makeConfig(2, 2);

    rig.backend.start(config);
    check(rig.notifications.size() == 1);
    check(rig.notifications[0] == DeviceNotification::DevicesChanged);

    rig.backend.start(config);
    rig.backend.stop();
    check(rig.notifications.size() == 1);

    auto devices = rig.backend.getDevices();
    check(devices[0].inputChannels == 4);
    check(devices[0].duplexChannels == 4);
    check(devices[0].sampleRates == MakeASound::Vector<int> {44100, 48000});
    check(devices[0].currentSampleRate == 48000);
    check(devices[1].inputChannels == 2);
};

auto tMessages = test("ASIOBackend/answersTheDriversMessages") = []
{
    auto rig = Rig {};
    auto& script = rig.script;
    auto& requests = rig.backend.getDriverRequests();
    auto config = rig.makeConfig(2, 2);

    rig.backend.start(config);

    check(script.send(kAsioEngineVersion) == 2);
    check(script.send(kAsioSupportsTimeInfo) == 1);
    check(script.send(kAsioSupportsTimeCode) == 0);
    check(script.send(kAsioSelectorSupported, kAsioResetRequest) == 1);
    check(script.send(kAsioSelectorSupported, kAsioOverload) == 1);
    check(script.send(kAsioSelectorSupported, kAsioSupportsTimeCode) == 0);
    check(script.send(kAsioSelectorSupported, 9999) == 0);

    check(script.send(kAsioResyncRequest) == 1);
    check(!requests.any());

    check(script.send(kAsioResetRequest) == 1);
    check(script.send(kAsioLatenciesChanged) == 1);
    check(script.send(kAsioBufferSizeChange, 256) == 1);
    script.callbacks.load()->sampleRateDidChange(44100.0);

    check(requests.reset && requests.latenciesChanged && requests.bufferSizeChange
          && requests.sampleRateChange);
    check(requests.blockSize == 256);
    check(rig.backend.isRunning());
    check(script.numCreated == 1);

    rig.backend.start(config);
    check(!requests.any());
};

auto tAllocations = test("ASIOBackend/theAudioCallbackDoesNotAllocate") = []
{
    auto rig = Rig {};
    auto& script = rig.script;

    rig.backend.callback = [](AudioCallbackInfo& info)
    {
        for (auto sample = 0; sample < info.numSamples; ++sample)
            info.outputChannels[0][sample] = info.inputChannels[0][sample];
    };

    check(rig.backend.start(rig.makeConfig(4, 4)) == Error::NoError);

    auto stats = FilesTestHelpers::allocationsIn(
        [&]
        {
            for (auto block = 0; block < 20; ++block)
            {
                script.switchTo(block % 2);
                script.callbacks.load()->bufferSwitch(block % 2, ASIOTrue);
            }

            script.send(kAsioOverload);
            script.send(kAsioResetRequest);
            script.callbacks.load()->sampleRateDidChange(44100.0);
            script.switchTo(0);
        });

    check(stats.count == 0);
};

struct FacadeRig
{
    FacadeRig()
        : manager(MakeASound::DeviceBackendTestAccess::make(makeBackends()))
    {
    }

    EA::OwnedVector<MakeASound::DeviceBackend> makeBackends()
    {
        auto backends = EA::OwnedVector<MakeASound::DeviceBackend> {};
        backends.createDerived<AsioManager>(
            listTwoDrivers, makeFactory(script), neverRecover);
        backends.createDerived<MakeASound::MiniAudio::DeviceManager>();
        return backends;
    }

    Script script;
    MakeASound::DeviceManager manager;
};

auto tFacade = test("ASIOBackend/switchesToMiniAudioAndBack") = []
{
    auto rig = FacadeRig {};
    auto& manager = rig.manager;
    auto numDirty = 0;

    check(manager.getBackend() != Backend::ASIO);
    check(manager.getAvailableBackends().contains(Backend::ASIO));
    check(manager.getAvailableBackends().front() != Backend::ASIO
          || manager.getAvailableBackends().size() == 1);
    manager.getDevices();
    check(rig.script.numCreated == 0);

    for (auto round = 0; round < 3; ++round)
    {
        check(manager.setBackend(Backend::ASIO) == Error::NoError);
        check(manager.getBackend() == Backend::ASIO);
        check(manager.start(manager.getDefaultDuplexConfig(),
                            [&](AudioCallbackInfo& info) { numDirty += info.dirty; })
              == Error::NoError);
        check(manager.isRunning());
        rig.script.switchTo(0);
        rig.script.switchTo(1);
        check(numDirty == round + 1);

        check(manager.setBackend(Backend::Null) == Error::NoError);
        check(rig.script.numAlive == 0);
        check(manager.getBackend() == Backend::Null);

        auto config = manager.getDefaultOutputConfig();

        if (!config.output.has_value())
        {
            auto device = manager.getDefaultOutputDevice();
            device.outputChannels = 2;
            config.output = StreamParameters(device, false);
        }

        config.sampleRate = 48000;
        check(manager.start(config, [](AudioCallbackInfo&) {}) == Error::NoError);
        check(manager.isRunning());
    }

    check(manager.drainNotifications().contains(DeviceNotification::DevicesChanged));
};

auto tUntouched = test("ASIOBackend/theRealManagerDefaultsToMiniAudio") = []
{
    auto manager = MakeASound::DeviceManager {};
    check(manager.getBackend() != Backend::ASIO);
};

using MakeASound::ASIO::RecoveryTimings;

constexpr auto quickRecovery = RecoveryTimings {.watchInterval = {5},
                                                .starvationTimeout = {5000},
                                                .shortestRetry = {5},
                                                .longestRetry = {20}};

constexpr auto quickStarvation = RecoveryTimings {.watchInterval = {5},
                                                  .starvationTimeout = {150},
                                                  .shortestRetry = {5},
                                                  .longestRetry = {20}};

constexpr auto severalWatches = 40;

bool waitUntil(const std::function<bool()>& condition)
{
    constexpr auto patienceMs = 10000;

    for (auto waited = 0; waited < patienceMs; ++waited)
    {
        if (condition())
            return true;

        eacp::Time::sleepMS(1);
    }

    return condition();
}

// A backend on a driver whose audio thread runs whenever it is started and plugged.
class RecoveryRig
{
public:
    explicit RecoveryRig(const RecoveryTimings& timings = quickRecovery)
    {
        backend.emplace(listTwoDrivers, makeFactory(script), timings);

        backend->notify = [this](DeviceNotification notification)
        {
            {
                auto lock = eacp::Threads::ScopedLock(noticesMutex);
                notices.push_back(notification);
            }

            if (onNotice)
                onNotice(notification);
        };

        backend->callback = [this](AudioCallbackInfo& info)
        {
            if (info.dirty)
            {
                dirtyBlockSize = info.maxBlockSize;
                dirtySampleRate = info.sampleRate;
                ++numDirty;
            }

            ++numBlocks;
        };

        audio.start([this] { runAudio(); });
    }

    ~RecoveryRig()
    {
        script.loadHangs = false;
        script.latencyHangs = false;
        backend.reset();
        stopAudio();
    }

    RecoveryRig(const RecoveryRig&) = delete;
    RecoveryRig& operator=(const RecoveryRig&) = delete;

    void stopAudio()
    {
        audioQuits = true;
        audio.join();
    }

    StreamConfig makeConfig(int sampleRate = 48000)
    {
        auto device = backend->getDevices()[0];
        auto config = StreamConfig {};
        config.sampleRate = sampleRate;
        config.maxBlockSize = 128;
        config.input = StreamParameters(device, true, 2);
        config.output = StreamParameters(device, false, 2);
        return config;
    }

    bool startStreaming(int sampleRate = 48000)
    {
        return backend->start(makeConfig(sampleRate)) == Error::NoError
               && waitUntil([&] { return numBlocks > 0; });
    }

    int count(DeviceNotification notification)
    {
        auto lock = eacp::Threads::ScopedLock(noticesMutex);
        return static_cast<int>(std::ranges::count(notices, notification));
    }

    bool waitForRecovery()
    {
        return waitUntil(
            [&]
            {
                return count(DeviceNotification::Started) > 0
                       && backend->isRunning() && numDirty > 0;
            });
    }

    bool recoveredOnce()
    {
        return count(DeviceNotification::Stopped) == 1
               && count(DeviceNotification::Started) == 1 && numDirty == 1;
    }

    bool isReleased() const
    {
        return script.numAlive == 0 && script.buffers.empty()
               && !backend->isRunning() && backend->getStreamBlockSize() == 0;
    }

    Script script;
    std::function<void(DeviceNotification)> onNotice;

    std::atomic<int> numBlocks {0};
    std::atomic<int> numDirty {0};
    std::atomic<int> dirtyBlockSize {0};
    std::atomic<int> dirtySampleRate {0};

    std::optional<AsioManager> backend;

private:
    void runAudio()
    {
        for (auto half = 0; !audioQuits; half = 1 - half)
        {
            if (script.streaming && !script.unplugged)
                script.switchTo(half);

            eacp::Time::sleepMS(1);
        }
    }

    eacp::Threads::Mutex noticesMutex;
    std::vector<DeviceNotification> notices;

    std::atomic<bool> audioQuits {false};
    eacp::Threads::Thread audio;
};

auto tReset = test("ASIORecovery/resetReopensWithTheDriversNewBlockSize") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());

    rig.script.minimumSize = rig.script.maximumSize = 512;
    rig.script.preferredSize = 512;
    rig.script.send(kAsioResetRequest);

    check(rig.waitForRecovery());
    check(rig.recoveredOnce());
    check(rig.dirtyBlockSize == 512);
    check(rig.backend->getStreamBlockSize() == 512);
    check(rig.backend->getStreamSampleRate() == 48000);
    check(rig.backend->getStreamLatency() == 532);
    check(rig.script.numCreated == 2);
    check(rig.script.numStops == 1);
    check(rig.script.numDisposes == 1);
    check(rig.script.numRateChanges == 0);
    check(rig.script.callingThreads.size() == 1);
};

auto tResetPreferred = test("ASIORecovery/resetFollowsOnlyAChangedPreference") = []
{
    for (auto [preferred, expected]: {std::pair {256L, 128}, std::pair {1024L, 1024}})
    {
        auto rig = RecoveryRig {};
        check(rig.startStreaming());

        rig.script.preferredSize = preferred;
        rig.script.send(kAsioResetRequest);

        check(rig.waitForRecovery());
        check(rig.dirtyBlockSize == expected);
    }
};

auto tBufferSize = test("ASIORecovery/bufferSizeChangeReopensAtTheNamedSize") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());

    rig.script.send(kAsioBufferSizeChange, 512);

    check(rig.waitForRecovery());
    check(rig.recoveredOnce());
    check(rig.backend->getStreamBlockSize() == 512);
};

auto tRate = test("ASIORecovery/externalRateChangeIsAdopted") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());

    rig.script.moveRate(44100.0);

    check(rig.waitForRecovery());
    check(rig.recoveredOnce());
    check(rig.dirtySampleRate == 44100);
    check(rig.backend->getStreamSampleRate() == 44100);
    check(rig.script.numRateChanges == 0);
    check(rig.backend->getDevices()[0].currentSampleRate == 44100);
    check(rig.count(DeviceNotification::DevicesChanged) == 2);
};

auto tOwnRate = test("ASIORecovery/ourOwnRateChangeIsIgnored") = []
{
    auto rig = RecoveryRig {};
    rig.script.announcesOwnRate = true;

    check(rig.startStreaming(44100));
    rig.script.moveRate(44100.0);
    eacp::Time::sleepMS(severalWatches);

    check(rig.script.numRateChanges == 1);
    check(rig.script.numStarts == 1);
    check(rig.count(DeviceNotification::Stopped) == 0);
    check(!rig.backend->getDriverRequests().any());
};

auto tLatencies = test("ASIORecovery/latenciesAreReadWithoutAReopen") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());
    check(rig.backend->getStreamLatency() == 148);

    rig.script.extraLatency = 30;
    rig.script.send(kAsioLatenciesChanged);

    check(waitUntil([&] { return rig.backend->getStreamLatency() == 178; }));
    check(rig.script.numStarts == 1);
    check(rig.count(DeviceNotification::Stopped) == 0);
};

auto tBurst = test("ASIORecovery/aBurstReopensOnce") = []
{
    auto timings = quickRecovery;
    timings.watchInterval = {60};
    auto rig = RecoveryRig {timings};
    check(rig.startStreaming());

    for (auto repeat = 0; repeat < 5; ++repeat)
    {
        rig.script.send(kAsioLatenciesChanged);
        rig.script.send(kAsioBufferSizeChange, 256);
        rig.script.send(kAsioResetRequest);
        rig.script.moveRate(44100.0);
    }

    check(rig.waitForRecovery());
    eacp::Time::sleepMS(150);

    check(rig.recoveredOnce());
    check(rig.script.numStarts == 2);
    check(rig.backend->getStreamBlockSize() == 256);
    check(rig.backend->getStreamSampleRate() == 44100);
};

auto tPace = test("ASIORecovery/aDriverThatAlwaysAsksIsReopenedAtABoundedPace") = []
{
    auto timings = quickRecovery;
    timings.shortestRetry = {50};
    timings.longestRetry = {100};
    auto rig = RecoveryRig {timings};
    rig.script.resetsOnStart = true;

    auto beganUs = MakeASound::steadyNowUs();
    check(rig.startStreaming());
    check(waitUntil([&] { return rig.script.numStarts >= 5; }));
    check(MakeASound::steadyNowUs() - beganUs >= 150000);
};

auto tFailedReopen = test("ASIORecovery/aFailedReopenIsRetried") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());

    rig.script.loadResult = E_FAIL;
    rig.script.send(kAsioResetRequest);

    check(waitUntil([&] { return rig.script.numLoads >= 4; }));
    check(!rig.backend->isRunning());
    check(rig.backend->getLastError() != Error::NoError);
    check(rig.count(DeviceNotification::Started) == 0);

    rig.script.loadResult = S_OK;

    check(rig.waitForRecovery());
    check(rig.recoveredOnce());
    check(rig.backend->getLastError() == Error::NoError);
};

auto tFailedStart = test("ASIORecovery/aFailedStartIsRetriedUnlessItCannotPass") = []
{
    auto rig = RecoveryRig {};
    rig.script.loadResult = E_FAIL;

    check(rig.backend->start(rig.makeConfig()) != Error::NoError);
    check(waitUntil([&] { return rig.script.numLoads >= 3; }));
    rig.script.loadResult = S_OK;
    check(rig.waitForRecovery());
    check(rig.count(DeviceNotification::Stopped) == 0);
    rig.backend->stop();

    auto loadsAfter = [&](Error expected)
    {
        auto before = rig.script.numLoads.load();
        check(rig.backend->start(rig.makeConfig(44100)) == expected);
        eacp::Time::sleepMS(severalWatches);
        return rig.script.numLoads - before;
    };

    rig.script.setRateResult = ASE_NoClock;
    check(loadsAfter(Error::INVALID_PARAMETER) == 1);

    rig.script.setRateResult = ASE_OK;
    rig.script.createResult = ASE_NoMemory;
    rig.backend->autoRecover = false;
    check(loadsAfter(Error::MEMORY_ERROR) == 1);
};

auto tStarvation = test("ASIORecovery/aSilentDriverIsReopenedUntilItReturns") = []
{
    auto rig = RecoveryRig {quickStarvation};
    check(rig.startStreaming());

    rig.script.unplugged = true;

    check(waitUntil([&] { return rig.script.numStarts >= 3; }));
    check(!rig.backend->isRunning());
    check(rig.count(DeviceNotification::Stopped) == 1);
    check(rig.count(DeviceNotification::Started) == 0);

    rig.script.unplugged = false;
    check(rig.waitForRecovery());
};

auto tStarvationOff = test("ASIORecovery/withoutAutoRecoverASilentDriverIsLeft") = []
{
    auto timings = quickRecovery;
    timings.starvationTimeout = {10};
    auto rig = RecoveryRig {timings};
    rig.backend->autoRecover = false;
    check(rig.startStreaming());

    rig.script.unplugged = true;
    eacp::Time::sleepMS(severalWatches);

    check(rig.backend->isRunning());
    check(rig.count(DeviceNotification::Stopped) == 0);
    check(rig.script.numCreated == 1);
};

auto tResetOff = test("ASIORecovery/withoutAutoRecoverAResetStopsTheStream") = []
{
    auto rig = RecoveryRig {};
    rig.backend->autoRecover = false;
    check(rig.startStreaming());

    rig.script.extraLatency = 30;
    rig.script.send(kAsioLatenciesChanged);
    check(waitUntil([&] { return rig.backend->getStreamLatency() == 178; }));

    rig.script.send(kAsioResetRequest);
    check(waitUntil([&] { return rig.count(DeviceNotification::Stopped) == 1; }));
    eacp::Time::sleepMS(severalWatches);

    check(rig.isReleased());
    check(rig.script.numCreated == 1);
};

void hangInRecovery(RecoveryRig& rig)
{
    check(rig.startStreaming());
    rig.script.loadHangs = true;
    rig.script.send(kAsioResetRequest);
    check(waitUntil([&] { return rig.script.numLoads == 2; }));
}

void runWhileRecoveryHangs(RecoveryRig& rig, const std::function<void()>& work)
{
    auto entered = std::atomic<bool> {false};
    auto user = eacp::Threads::Thread {[&]
                                       {
                                           entered = true;
                                           work();
                                       }};

    check(waitUntil([&] { return entered.load(); }));
    eacp::Time::sleepMS(20);
    rig.script.loadHangs = false;
    user.join();
}

auto tStopWins = test("ASIORecovery/stopWinsOverAReopenUnderWay") = []
{
    for (auto switchBackend: {false, true})
    {
        auto rig = RecoveryRig {};
        hangInRecovery(rig);

        runWhileRecoveryHangs(rig,
                              [&]
                              {
                                  if (switchBackend)
                                      rig.backend->setBackend(Backend::ASIO);
                                  else
                                      rig.backend->stop();
                              });

        check(rig.isReleased());
        eacp::Time::sleepMS(severalWatches);
        check(rig.isReleased());
        check(rig.script.numLoads == 2);
        check(rig.count(DeviceNotification::Started) == 0);
        check(rig.backend->getLastError() == Error::NoError);
    }
};

auto tDestruction = test("ASIORecovery/destructionDuringAReopenIsClean") = []
{
    auto rig = RecoveryRig {};
    hangInRecovery(rig);
    runWhileRecoveryHangs(rig, [&] { rig.backend.reset(); });

    check(rig.script.numAlive == 0);
    check(rig.script.buffers.empty());
    check(rig.script.numLoads == 2);
};

auto tStopFromNotice = test("ASIORecovery/theHostMayStopFromTheNotification") = []
{
    auto rig = RecoveryRig {};
    rig.onNotice = [&](DeviceNotification notification)
    {
        if (notification == DeviceNotification::Stopped)
            rig.backend->stop();
    };

    check(rig.startStreaming());
    rig.script.send(kAsioResetRequest);
    check(waitUntil([&] { return rig.count(DeviceNotification::Stopped) == 1; }));
    eacp::Time::sleepMS(severalWatches);

    check(rig.isReleased());
    check(rig.script.numCreated == 1);
};

auto tHang = test("ASIORecovery/aHangingDriverCallLeavesTheAudioRunning") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());

    rig.script.latencyHangs = true;
    rig.script.send(kAsioLatenciesChanged);
    check(waitUntil(
        [&] { return !rig.backend->getDriverRequests().latenciesChanged; }));

    auto before = rig.numBlocks.load();
    check(waitUntil([&] { return rig.numBlocks > before + 5; }));
};

auto tQuietWatch = test("ASIORecovery/neitherTheWatchNorARecoveredStreamAllocates") = []
{
    auto rig = RecoveryRig {};
    check(rig.startStreaming());
    rig.script.send(kAsioResetRequest);
    check(rig.waitForRecovery());
    rig.stopAudio();

    auto stats = FilesTestHelpers::allocationsIn(
        [&]
        {
            for (auto block = 0; block < 40; ++block)
            {
                rig.script.switchTo(block % 2);
                eacp::Time::sleepMS(1);
            }
        });

    check(stats.count == 0);
};
} // namespace
} // namespace ASIODeviceManagerTests
