// The ASIO driver layer over a scripted IASIO and a scratch registry key: no
// installed driver is loaded, and HKLM is not read.

#include <MakeASound/ASIO/DriverHost.h>

#include <eacp/Core/Threads/ThreadUtils.h>

#include <NanoTest/NanoTest.h>

#include <objbase.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace ASIOTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::ASIO;

namespace
{
constexpr auto fakeClassId = "{12345678-9abc-DEF0-1234-56789abcdef0}";

DriverEntry makeEntry()
{
    return {.name = "Fake", .classId = fakeClassId, .description = "Fake"};
}

// What the fake drivers answer, and what was done to them.
struct Script
{
    void recordCall() { callingThreads.insert(eacp::Threads::currentThreadId()); }

    HRESULT loadResult = S_OK;
    bool createsNothing = false;
    bool initSucceeds = true;
    std::string errorMessage;

    ASIOError channelsResult = ASE_OK;
    ASIOError bufferSizeResult = ASE_OK;
    ASIOError sampleRateResult = ASE_OK;
    ASIOError latenciesResult = ASE_OK;

    int numCreated = 0;
    int numAlive = 0;
    int mostAlive = 0;
    int numStreamCalls = 0;
    void* ownerWindow = nullptr;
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
        script.mostAlive = std::max(script.mostAlive, script.numAlive);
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

    ASIOBool init(void* window) override
    {
        script.recordCall();
        script.ownerWindow = window;
        return script.initSucceeds ? ASIOTrue : ASIOFalse;
    }

    void getDriverName(char* name) override
    {
        script.recordCall();
        std::snprintf(name, 32, "Fake ASIO");
    }

    long getDriverVersion() override
    {
        script.recordCall();
        return 7;
    }

    void getErrorMessage(char* text) override
    {
        script.recordCall();
        std::snprintf(text, 124, "%s", script.errorMessage.c_str());
    }

    ASIOError getChannels(long* inputs, long* outputs) override
    {
        script.recordCall();
        *inputs = 1;
        *outputs = 2;
        return script.channelsResult;
    }

    ASIOError getLatencies(long* input, long* output) override
    {
        script.recordCall();
        *input = 300;
        *output = 400;
        return script.latenciesResult;
    }

    ASIOError getBufferSize(long* minimum,
                            long* maximum,
                            long* preferred,
                            long* granularity) override
    {
        script.recordCall();
        *minimum = 64;
        *maximum = 1024;
        *preferred = 256;
        *granularity = -1;
        return script.bufferSizeResult;
    }

    ASIOError canSampleRate(ASIOSampleRate rate) override
    {
        script.recordCall();
        return rate == 44100.0 || rate == 48000.0 ? ASE_OK : ASE_NoClock;
    }

    ASIOError getSampleRate(ASIOSampleRate* rate) override
    {
        script.recordCall();
        *rate = 48000.0;
        return script.sampleRateResult;
    }

    ASIOError getChannelInfo(ASIOChannelInfo* info) override
    {
        script.recordCall();
        auto* side = info->isInput == ASIOTrue ? "In" : "Out";
        std::snprintf(
            info->name, sizeof(info->name), "%s %ld", side, info->channel + 1);
        info->type = info->isInput == ASIOTrue ? ASIOSTInt32LSB : ASIOSTFloat32LSB;
        return ASE_OK;
    }

    ASIOError start() override { return refuseStreamCall(); }
    ASIOError stop() override { return refuseStreamCall(); }
    ASIOError setSampleRate(ASIOSampleRate) override { return refuseStreamCall(); }
    ASIOError setClockSource(long) override { return refuseStreamCall(); }
    ASIOError disposeBuffers() override { return refuseStreamCall(); }
    ASIOError controlPanel() override { return refuseStreamCall(); }
    ASIOError future(long, void*) override { return refuseStreamCall(); }
    ASIOError outputReady() override { return refuseStreamCall(); }

    ASIOError getClockSources(ASIOClockSource*, long*) override
    {
        return refuseStreamCall();
    }

    ASIOError getSamplePosition(ASIOSamples*, ASIOTimeStamp*) override
    {
        return refuseStreamCall();
    }

    ASIOError createBuffers(ASIOBufferInfo*, long, long, ASIOCallbacks*) override
    {
        return refuseStreamCall();
    }

private:
    ASIOError refuseStreamCall()
    {
        ++script.numStreamCalls;
        return ASE_InvalidMode;
    }

    Script& script;
    ULONG references = 1;
};

DriverFactory makeFactory(Script& script)
{
    return [&script](const CLSID&, IASIO** driver) -> HRESULT
    {
        script.recordCall();

        if (FAILED(script.loadResult) || script.createsNothing)
            return script.loadResult;

        *driver = new FakeDriver {script};
        return S_OK;
    };
}

std::vector<int> listSizes(int minimum, int maximum, int preferred, int granularity)
{
    auto sizes = getSupportedBlockSizes({.minimum = minimum,
                                         .maximum = maximum,
                                         .preferred = preferred,
                                         .granularity = granularity});
    return {sizes.begin(), sizes.end()};
}

using Sizes = std::vector<int>;

class ScratchKey
{
public:
    ScratchKey()
        : path(L"Software\\MakeASoundASIOTests-"
               + std::to_wstring(GetCurrentProcessId()))
    {
    }

    ~ScratchKey() { RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str()); }

    ScratchKey(const ScratchKey&) = delete;
    ScratchKey& operator=(const ScratchKey&) = delete;

    void addDriver(const std::wstring& name) const
    {
        auto key = HKEY {};

        if (RegCreateKeyExW(HKEY_CURRENT_USER,
                            (path + L"\\" + name).c_str(),
                            0,
                            nullptr,
                            REG_OPTION_VOLATILE,
                            KEY_WRITE,
                            nullptr,
                            &key,
                            nullptr)
            == ERROR_SUCCESS)
            RegCloseKey(key);
    }

    void setText(const std::wstring& name,
                 const wchar_t* value,
                 const std::wstring& text) const
    {
        auto numBytes = (text.size() + 1) * sizeof(wchar_t);

        RegSetKeyValueW(HKEY_CURRENT_USER,
                        (path + L"\\" + name).c_str(),
                        value,
                        REG_SZ,
                        text.c_str(),
                        static_cast<DWORD>(numBytes));
    }

    void setNumber(const std::wstring& name, const wchar_t* value) const
    {
        auto number = DWORD {1};

        RegSetKeyValueW(HKEY_CURRENT_USER,
                        (path + L"\\" + name).c_str(),
                        value,
                        REG_DWORD,
                        &number,
                        sizeof(number));
    }

    const std::wstring path;
};

auto tPowersOfTwo = test("ASIO/BlockSizes/minusOneDoublesFromTheMinimum") = []
{
    check(listSizes(64, 1024, 256, -1) == Sizes {64, 128, 256, 512, 1024});
    check(listSizes(48, 400, 96, -1) == Sizes {48, 96, 192, 384});
    check(listSizes(64, 512, 100, -1) == Sizes {64, 100, 128, 256, 512});
};

auto tGranularityZero =
    test("ASIO/BlockSizes/zeroGranularityListsTheNamedSizes") = []
{
    check(listSizes(256, 256, 256, 0) == Sizes {256});
    check(listSizes(64, 1024, 256, 0) == Sizes {64, 256, 1024});
};

auto tGranularityStep = test("ASIO/BlockSizes/positiveGranularityIsAStep") = []
{
    check(listSizes(32, 160, 64, 32) == Sizes {32, 64, 96, 128, 160});
    check(listSizes(10, 14, 12, 1) == Sizes {10, 11, 12, 13, 14});
    check(listSizes(100, 250, 150, 100) == Sizes {100, 150, 200});
};

auto tThinned = test("ASIO/BlockSizes/longRangeIsThinnedToPowersOfTwo") = []
{
    check(listSizes(30, 1000, 441, 1) == Sizes {30, 32, 64, 128, 256, 441, 512});
    check(listSizes(16, 2048, 480, 16)
          == Sizes {16, 32, 64, 128, 256, 480, 512, 1024, 2048});
};

auto tFixedSize = test("ASIO/BlockSizes/oneSizeWhateverTheGranularity") = []
{
    for (auto granularity: {-1, 0, 1, 32})
        check(listSizes(512, 512, 512, granularity) == Sizes {512});
};

auto tBadSizes = test("ASIO/BlockSizes/badValuesLeaveOnlyUsableSizes") = []
{
    check(listSizes(0, 0, 0, 0).empty());
    check(listSizes(-1, 512, 0, -1).empty());
    check(listSizes(0, 512, 256, -1) == Sizes {256});
    check(listSizes(512, 64, 128, 1) == Sizes {128});
    check(listSizes(64, 256, 4096, -1) == Sizes {64, 128, 256});
    check(listSizes(64, 256, 128, -5) == Sizes {64, 128, 256});

    constexpr auto largest = std::numeric_limits<int>::max();
    check(listSizes(1, largest, 256, -1).size() == 31);
    check(listSizes(1, largest, 256, 1).size() == 31);
};

auto tErrors = test("ASIO/Errors/everyCodeMaps") = []
{
    check(getError(ASE_OK) == Error::NoError);
    check(getError(ASE_SUCCESS) == Error::NoError);
    check(getError(ASE_NotPresent) == Error::INVALID_DEVICE);
    check(getError(ASE_HWMalfunction) == Error::DRIVER_ERROR);
    check(getError(ASE_InvalidParameter) == Error::INVALID_PARAMETER);
    check(getError(ASE_InvalidMode) == Error::INVALID_USE);
    check(getError(ASE_SPNotAdvancing) == Error::INVALID_USE);
    check(getError(ASE_NoClock) == Error::DRIVER_ERROR);
    check(getError(ASE_NoMemory) == Error::MEMORY_ERROR);
    check(getError(-1) == Error::UNKNOWN_ERROR);
};

auto tEntries = test("ASIO/Registry/malformedEntriesAreRefused") = []
{
    auto entry = makeDriverEntry("Name", fakeClassId, "Words");
    check(entry.has_value());
    check(entry->name == "Name");
    check(entry->classId == fakeClassId);
    check(entry->description == "Words");

    check(makeDriverEntry("Name", fakeClassId, "")->description == "Name");
    check(!makeDriverEntry("", fakeClassId, "Words"));
    check(!makeDriverEntry("Name", "", "Words"));
    check(!makeDriverEntry("Name", "12345678-9abc-DEF0-1234-56789abcdef0", ""));
    check(!makeDriverEntry("Name", "{12345678-9abc-DEF0-1234-56789abcdeg0}", ""));
    check(!makeDriverEntry("Name", "{123456789abc-DEF0-1234-56789abcdef0--}", ""));
};

auto tRegistry = test("ASIO/Registry/listsWellFormedSubkeys") = []
{
    auto key = ScratchKey {};
    auto classId = std::wstring {L"{12345678-9abc-DEF0-1234-56789abcdef0}"};

    check(getDriversRegisteredUnder(HKEY_CURRENT_USER, key.path).empty());

    key.addDriver(L"A \u00e9");
    key.setText(L"A \u00e9", L"CLSID", classId);
    key.setText(L"A \u00e9", L"Description", L"First");
    key.addDriver(L"B no class id");
    key.addDriver(L"C class id of the wrong type");
    key.setNumber(L"C class id of the wrong type", L"CLSID");
    key.addDriver(L"D bad class id");
    key.setText(L"D bad class id", L"CLSID", L"{nonsense}");
    key.addDriver(L"E no description");
    key.setText(L"E no description", L"CLSID", classId);

    auto drivers = getDriversRegisteredUnder(HKEY_CURRENT_USER, key.path);

    check(drivers.size() == 2);
    check(drivers[0].name == "A \xc3\xa9");
    check(drivers[0].classId == fakeClassId);
    check(drivers[0].description == "First");
    check(drivers[1].name == "E no description");
    check(drivers[1].description == "E no description");
};

auto tThreadPumps = test("ASIO/Thread/isAnApartmentThatPumpsMessages") = []
{
    auto thread = DriverThread {};
    auto type = APTTYPE_MTA;
    auto qualifier = APTTYPEQUALIFIER_NONE;
    auto window = HWND {};

    check(!thread.isRunning());

    auto error = thread.run(
        [&]
        {
            CoGetApartmentType(&type, &qualifier);
            window = CreateWindowExW(0,
                                     L"STATIC",
                                     L"",
                                     WS_POPUP,
                                     0,
                                     0,
                                     0,
                                     0,
                                     nullptr,
                                     nullptr,
                                     GetModuleHandleW(nullptr),
                                     nullptr);
        });

    check(error == Error::NoError);
    check(thread.isRunning());
    check(type == APTTYPE_STA || type == APTTYPE_MAINSTA);
    check(window != nullptr);

    auto answer = DWORD_PTR {};
    check(SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_NORMAL, 5000, &answer)
          != 0);

    thread.run([&] { DestroyWindow(window); });
};

auto tThreadNests = test("ASIO/Thread/runsInlineFromItself") = []
{
    auto thread = DriverThread {};
    auto numRuns = 0;

    thread.run([&] { thread.run([&] { ++numRuns; }); });
    check(numRuns == 1);
};

auto tThreadSharesOne = test("ASIO/Thread/servesManyCallersOnOneThread") = []
{
    constexpr auto numCallers = 8;
    constexpr auto runsPerCaller = 50;

    auto thread = DriverThread {};
    auto usedThreads = std::set<std::uint64_t> {};
    auto numRuns = 0;

    {
        auto callers = std::vector<eacp::Threads::Thread> {};

        for (auto caller = 0; caller < numCallers; ++caller)
            callers.emplace_back(
                [&]
                {
                    for (auto run = 0; run < runsPerCaller; ++run)
                        thread.run(
                            [&]
                            {
                                usedThreads.insert(eacp::Threads::currentThreadId());
                                ++numRuns;
                            });
                });

        for (auto& caller: callers)
            caller.join();
    }

    check(numRuns == numCallers * runsPerCaller);
    check(usedThreads.size() == 1);
};

auto tProbe = test("ASIO/Host/readsADriversCapabilities") = []
{
    auto script = Script {};
    auto host = DriverHost {makeFactory(script)};

    check(!host.isLoaded());
    check(host.load(makeEntry()).ok());
    check(host.isLoaded());
    check(script.ownerWindow != nullptr);

    auto [status, capabilities] = host.getCapabilities();

    check(status.ok());
    check(capabilities.name == "Fake ASIO");
    check(capabilities.version == 7);
    check(capabilities.inputs.size() == 1);
    check(capabilities.inputs[0].name == "In 1");
    check(capabilities.inputs[0].sampleType == ASIOSTInt32LSB);
    check(capabilities.outputs.size() == 2);
    check(capabilities.outputs[1].name == "Out 2");
    check(capabilities.outputs[1].sampleType == ASIOSTFloat32LSB);
    check(capabilities.currentSampleRate == 48000.0);
    check(capabilities.sampleRates.size() == 2);
    check(capabilities.sampleRates[0] == 44100);
    check(capabilities.sampleRates[1] == 48000);
    check(capabilities.bufferSizes.minimum == 64);
    check(capabilities.bufferSizes.maximum == 1024);
    check(capabilities.bufferSizes.preferred == 256);
    check(capabilities.bufferSizes.granularity == -1);
    check(capabilities.latencies.has_value());
    check(capabilities.latencies->input == 300);
    check(capabilities.latencies->output == 400);
    check(script.numStreamCalls == 0);
};

auto tOptionalAnswers = test("ASIO/Host/toleratesNoClockAndNoLatencies") = []
{
    auto script = Script {};
    script.sampleRateResult = ASE_NoClock;
    script.latenciesResult = ASE_InvalidMode;

    auto host = DriverHost {makeFactory(script)};
    host.load(makeEntry());

    auto [status, capabilities] = host.getCapabilities();

    check(status.ok());
    check(capabilities.currentSampleRate == 0.0);
    check(!capabilities.latencies);
};

auto tQueryFailure = test("ASIO/Host/reportsAFailedQuery") = []
{
    auto script = Script {};
    script.channelsResult = ASE_NotPresent;
    script.errorMessage = "Unplugged";

    auto host = DriverHost {makeFactory(script)};
    host.load(makeEntry());

    auto status = host.getCapabilities().status;
    check(status.error == Error::INVALID_DEVICE);
    check(status.message == "Unplugged");

    script.channelsResult = ASE_OK;
    script.bufferSizeResult = ASE_HWMalfunction;
    check(host.getCapabilities().status.error == Error::DRIVER_ERROR);

    script.bufferSizeResult = ASE_OK;
    check(host.getCapabilities().status.ok());
};

auto tInitFailure = test("ASIO/Host/initFailureReleasesTheDriver") = []
{
    auto script = Script {};
    script.initSucceeds = false;
    script.errorMessage = "No hardware";

    auto host = DriverHost {makeFactory(script)};
    auto status = host.load(makeEntry());

    check(status.error == Error::DRIVER_ERROR);
    check(status.message == "No hardware");
    check(!host.isLoaded());
    check(script.numAlive == 0);
    check(host.getCapabilities().status.error == Error::INVALID_USE);

    script.initSucceeds = true;
    check(host.load(makeEntry()).ok());
    check(host.isLoaded());
};

auto tLoadFailure = test("ASIO/Host/loadsAfterAFailedLoad") = []
{
    auto script = Script {};
    auto host = DriverHost {makeFactory(script)};

    script.loadResult = REGDB_E_CLASSNOTREG;
    check(host.load(makeEntry()).error == Error::INVALID_DEVICE);

    script.loadResult = HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    check(host.load(makeEntry()).error == Error::DRIVER_ERROR);

    script.loadResult = S_OK;
    script.createsNothing = true;
    check(host.load(makeEntry()).error == Error::DRIVER_ERROR);

    script.createsNothing = false;
    auto malformed = makeEntry();
    malformed.classId = "nonsense";
    check(host.load(malformed).error == Error::INVALID_PARAMETER);
    check(script.numCreated == 0);
    check(!host.isLoaded());

    check(host.load(makeEntry()).ok());
    check(host.getCapabilities().status.ok());
};

auto tMissingDriver = test("ASIO/Host/unregisteredClassIdFailsToLoad") = []
{
    auto host = DriverHost {};

    check(host.load(makeEntry()).error == Error::INVALID_DEVICE);
    check(!host.isLoaded());
};

auto tOneAtATime = test("ASIO/Host/holdsOneDriverAtATime") = []
{
    auto script = Script {};
    auto host = DriverHost {makeFactory(script)};

    host.load(makeEntry());
    host.load(makeEntry());

    check(script.numCreated == 2);
    check(script.mostAlive == 1);
    check(script.numAlive == 1);

    host.unload();
    check(script.numAlive == 0);
    check(!host.isLoaded());

    host.unload();
    check(host.load(makeEntry()).ok());
};

auto tShutdown = test("ASIO/Host/releasesOnShutdownFromTheDriverThread") = []
{
    auto script = Script {};

    {
        auto host = DriverHost {makeFactory(script)};
        host.load(makeEntry());
        host.getCapabilities();

        auto elsewhere = eacp::Threads::Thread {[&] { host.getCapabilities(); }};
        elsewhere.join();

        check(script.numAlive == 1);
    }

    check(script.numAlive == 0);
    check(script.callingThreads.size() == 1);
    check(!script.callingThreads.contains(eacp::Threads::currentThreadId()));
};

auto tIdle = test("ASIO/Host/idleHostTouchesNoDriver") = []
{
    auto script = Script {};

    {
        auto host = DriverHost {makeFactory(script)};
        host.unload();
        check(!host.isLoaded());
        check(host.getCapabilities().status.error == Error::INVALID_USE);
    }

    check(script.callingThreads.empty());
};
} // namespace
} // namespace ASIOTests
