// What a settings UI asks of the ASIO backend, over a scripted IASIO: the driver's
// control panel and the block sizes it allows.

#include <MakeASound/ASIO/ASIODeviceManager.h>

#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace ASIOControlPanelTests
{
using namespace nano;
using MakeASound::Backend;
using MakeASound::Error;
using MakeASound::StreamConfig;
using MakeASound::StreamParameters;
using MakeASound::ASIO::DriverEntry;

using AsioManager = MakeASound::ASIO::DeviceManager;

namespace
{
constexpr auto maximumBlock = 1024;

struct Script
{
    std::atomic<bool> holdsPanel {false};
    std::atomic<bool> panelShown {false};
    std::atomic<int> numPanels {0};
    std::atomic<std::uint64_t> panelThread {0};
    std::atomic<std::uint64_t> initThread {0};
    std::atomic<int> numLoads {0};
    std::atomic<ASIOError> panelResult {ASE_OK};
    std::atomic<ASIOCallbacks*> callbacks {nullptr};
    double rate = 44100.0;
};

// Allows one block size, which doubles past 48 kHz.
class FakeDriver final : public IASIO
{
public:
    explicit FakeDriver(Script& scriptToUse)
        : script(scriptToUse)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override
    {
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        auto remaining = --references;

        if (remaining == 0)
            delete this;

        return remaining;
    }

    ASIOBool init(void*) override
    {
        script.initThread = eacp::Threads::currentThreadId();
        ++script.numLoads;
        return ASIOTrue;
    }

    void getDriverName(char* name) override { std::snprintf(name, 32, "Fake"); }
    long getDriverVersion() override { return 1; }
    void getErrorMessage(char* text) override { text[0] = '\0'; }
    ASIOError start() override { return ASE_OK; }
    ASIOError stop() override { return ASE_OK; }

    ASIOError getChannels(long* inputs, long* outputs) override
    {
        *inputs = 2;
        *outputs = 2;
        return ASE_OK;
    }

    ASIOError getLatencies(long* input, long* output) override
    {
        *input = 10;
        *output = 10;
        return ASE_OK;
    }

    ASIOError getBufferSize(long* minimum,
                            long* maximum,
                            long* preferred,
                            long* granularity) override
    {
        *minimum = *maximum = *preferred = script.rate > 48000.0 ? 256 : 128;
        *granularity = 0;
        return ASE_OK;
    }

    ASIOError canSampleRate(ASIOSampleRate) override { return ASE_OK; }

    ASIOError getSampleRate(ASIOSampleRate* rate) override
    {
        *rate = script.rate;
        return ASE_OK;
    }

    ASIOError setSampleRate(ASIOSampleRate rate) override
    {
        script.rate = rate;
        return ASE_OK;
    }

    ASIOError getClockSources(ASIOClockSource*, long*) override
    {
        return ASE_NotPresent;
    }

    ASIOError setClockSource(long) override { return ASE_NotPresent; }

    ASIOError getSamplePosition(ASIOSamples*, ASIOTimeStamp*) override
    {
        return ASE_NotPresent;
    }

    ASIOError getChannelInfo(ASIOChannelInfo* info) override
    {
        std::snprintf(info->name, sizeof(info->name), "%ld", info->channel);
        info->type = ASIOSTInt32LSB;
        return ASE_OK;
    }

    ASIOError createBuffers(ASIOBufferInfo* infos,
                            long numChannels,
                            long,
                            ASIOCallbacks* callbacks) override
    {
        script.callbacks = callbacks;
        buffers.resize(static_cast<std::size_t>(numChannels) * 2);

        for (auto& buffer: buffers)
            buffer.assign(maximumBlock, 0);

        for (auto index = 0L; index < numChannels; ++index)
            for (auto half = 0; half < 2; ++half)
                infos[index].buffers[half] =
                    buffers[static_cast<std::size_t>(index * 2 + half)].data();

        return ASE_OK;
    }

    ASIOError disposeBuffers() override
    {
        buffers.clear();
        return ASE_OK;
    }

    ASIOError controlPanel() override
    {
        script.panelThread = eacp::Threads::currentThreadId();
        ++script.numPanels;

        if (script.panelResult != ASE_OK)
            return script.panelResult;

        script.panelShown = true;

        while (script.holdsPanel)
            eacp::Time::sleepMS(1);

        script.panelShown = false;
        return ASE_OK;
    }

    ASIOError future(long, void*) override { return ASE_InvalidParameter; }
    ASIOError outputReady() override { return ASE_NotPresent; }

private:
    Script& script;
    ULONG references = 1;
    std::vector<std::vector<std::int32_t>> buffers;
};

MakeASound::Vector<DriverEntry> listOneDriver()
{
    auto entries = MakeASound::Vector<DriverEntry> {};
    entries.add(DriverEntry {.name = "Only",
                             .classId = "{12345678-9abc-def0-1234-56789abcdef0}",
                             .description = "Only"});
    return entries;
}

template <typename Condition>
bool waitFor(const Condition& condition)
{
    for (auto attempt = 0; attempt < 5000 && !condition(); ++attempt)
        eacp::Time::sleepMS(1);

    return condition();
}

struct Rig
{
    Error start(int sampleRate)
    {
        auto config = StreamConfig {};
        config.output = StreamParameters(backend.getDevices()[0], false);
        config.sampleRate = sampleRate;
        config.maxBlockSize = 512;
        backend.callback = [](MakeASound::AudioCallbackInfo&) {};
        return backend.start(config);
    }

    bool showModalPanel()
    {
        script.holdsPanel = true;
        return backend.openControlPanel() == Error::NoError
               && waitFor([&] { return script.panelShown.load(); });
    }

    Script script;
    AsioManager backend {listOneDriver,
                         [this](const CLSID&, IASIO** driver) -> HRESULT
                         {
                             *driver = new FakeDriver {script};
                             return S_OK;
                         }};
};

auto tPanel = test("ASIOControlPanel/opensOnTheDriverThreadWithoutWaiting") = []
{
    auto rig = Rig {};
    auto& script = rig.script;

    check(!rig.backend.hasControlPanel());
    check(rig.backend.openControlPanel() == Error::NOT_SUPPORTED);

    check(rig.start(48000) == Error::NoError);
    check(rig.backend.hasControlPanel());

    script.holdsPanel = true;
    check(rig.backend.openControlPanel() == Error::NoError);
    check(waitFor([&] { return script.panelShown.load(); }));

    // Still open, and the caller is back: a second press opens no second one.
    check(rig.backend.openControlPanel() == Error::NoError);
    check(rig.backend.hasControlPanel());
    check(script.panelThread == script.initThread);
    check(script.panelThread != eacp::Threads::currentThreadId());

    script.holdsPanel = false;
    check(waitFor([&] { return !script.panelShown; }));
    check(script.numPanels == 1);

    rig.backend.stop();
    check(!rig.backend.hasControlPanel());
    check(rig.backend.openControlPanel() == Error::NOT_SUPPORTED);
};

auto tMissing = test("ASIOControlPanel/aDriverWithoutOneIsAskedOncePerStart") = []
{
    auto rig = Rig {};
    auto& backend = rig.backend;
    rig.script.panelResult = ASE_NotPresent;

    check(rig.start(48000) == Error::NoError);
    check(backend.openControlPanel() == Error::NoError);
    check(waitFor([&] { return !backend.hasControlPanel(); }));

    check(backend.isRunning());
    check(backend.openControlPanel() == Error::NOT_SUPPORTED);
    check(rig.script.numPanels == 1);

    check(rig.start(48000) == Error::NoError);
    check(backend.hasControlPanel());
};

auto tStop = test("ASIOControlPanel/stopWaitsForAModalOne") = []
{
    auto rig = Rig {};

    check(rig.start(48000) == Error::NoError);
    check(rig.showModalPanel());

    auto stopped = std::atomic<bool> {false};
    auto stopper = eacp::Threads::Thread {[&]
                                          {
                                              rig.backend.stop();
                                              stopped = true;
                                          }};

    eacp::Time::sleepMS(50);
    check(!stopped);
    check(rig.script.panelShown);

    rig.script.holdsPanel = false;
    stopper.join();
    check(stopped);

    check(rig.start(48000) == Error::NoError);
    check(waitFor(
        [&]
        {
            rig.backend.openControlPanel();
            return rig.script.numPanels == 2;
        }));
};

auto tDestroy = test("ASIOControlPanel/destructionWaitsForAModalOne") = []
{
    auto closer = eacp::Threads::Thread {};
    auto rig = std::make_unique<Rig>();
    auto& script = rig->script;

    check(rig->start(48000) == Error::NoError);
    check(rig->showModalPanel());

    auto closed = std::atomic<bool> {false};
    closer.start(
        [&]
        {
            eacp::Time::sleepMS(50);
            closed = true;
            script.holdsPanel = false;
        });

    rig.reset();
    check(closed);
};

auto tDestroyAtOnce = test("ASIOControlPanel/destructionMayOvertakeTheCall") = []
{
    for (auto attempt = 0; attempt < 50; ++attempt)
    {
        auto rig = Rig {};
        check(rig.start(48000) == Error::NoError);
        check(rig.backend.openControlPanel() == Error::NoError);
    }
};

auto tRecovery = test("ASIOControlPanel/recoveryWaitsForAModalOne") = []
{
    auto rig = Rig {};
    auto& script = rig.script;
    auto& backend = rig.backend;

    check(rig.start(48000) == Error::NoError);
    check(rig.showModalPanel());

    script.callbacks.load()->asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
    eacp::Time::sleepMS(200);
    check(script.numLoads == 1);
    check(script.panelShown);

    script.holdsPanel = false;
    check(waitFor([&] { return script.numLoads == 2; }));

    check(waitFor(
        [&]
        {
            script.callbacks.load()->bufferSwitch(0, ASIOTrue);
            return backend.hasControlPanel();
        }));

    check(waitFor(
        [&]
        {
            backend.openControlPanel();
            return script.numPanels == 2;
        }));
};

auto tSizes = test("ASIOControlPanel/offersTheSizesTheDriverAllowsAtItsRate") = []
{
    auto rig = Rig {};
    auto& backend = rig.backend;
    auto device = backend.getDevices()[0];

    check(backend.getBlockSizes(device).size() > 1);

    check(rig.start(48000) == Error::NoError);
    check(backend.getBlockSizes(device) == MakeASound::Vector<int> {128});

    check(rig.start(96000) == Error::NoError);
    check(backend.getBlockSizes(device) == MakeASound::Vector<int> {256});

    backend.stop();
    check(backend.getBlockSizes(device) == MakeASound::Vector<int> {256});
    check(backend.getBlockSizes({}).size() > 1);
};
} // namespace
} // namespace ASIOControlPanelTests
