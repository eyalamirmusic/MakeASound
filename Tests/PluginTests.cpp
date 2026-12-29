// PluginWrapper driven the way a format adapter drives it, with no host: layout
// negotiation, parameters by index and by host id, state through the wrapper's
// threading rules, how the buses reach the plugin in place and not, and MIDI in
// and out of a block.

#include "TestPlugins.h"

#include <MakeASound/Plugin/Core/HostProcess.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/TaskSemaphore.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound Tests";
    module.manufacturerCode = "MaSo";
    module.plugins.add(
        {.name = "Gain",
         .pluginCode = "Gain",
         .create = []
         {
             return TestPlugins::Module::create<TestPlugins::GainPlugin>(
                 TestPlugins::Module::gainStandIn);
         }});
    module.plugins.add(
        {.name = "Echo",
         .category = Category::Instrument,
         .pluginCode = "Echo",
         .create = []
         {
             return TestPlugins::Module::create<TestPlugins::SynthPlugin>(
                 TestPlugins::Module::echoStandIn);
         }});
    return module;
}
} // namespace MakeASound

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time. Inside one named after the file too, as
// in every suite: a unity build compiles several files as one translation unit.
namespace PluginTests
{
using namespace nano;
using namespace TestPlugins;

namespace
{
std::atomic<int> deferredLoads {0};

struct CountingGainPlugin : GainPlugin
{
    void loadStateExceptParameters(std::string_view data,
                                   StateContext context) override
    {
        GainPlugin::loadStateExceptParameters(data, context);
        ++deferredLoads;
        ++deferredHere;
    }

    int deferredHere = 0;
};

// A plugin with no snapshot, whose message-thread save fails.
struct ThrowingPlugin : Plugin
{
    std::string_view name() const override { return "Throwing"; }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    std::string saveState(StateContext) override
    {
        throw std::runtime_error("no document");
    }
};

struct RecordingListener : HostEditListener
{
    void beginParameterEdit(int) noexcept override {}
    void performParameterEdit(int, float) noexcept override {}
    void endParameterEdit(int) noexcept override {}
    void latencyChanged() noexcept override { ++latency; }
    void tailChanged() noexcept override { ++tail; }
    void parameterInfoChanged() noexcept override { ++info; }

    int latency = 0;
    int tail = 0;
    int info = 0;
};

bool near(float a, float b)
{
    return std::abs(a - b) < 1e-4f;
}

template <typename T = GainPlugin>
PluginWrapper makeWrapper(PluginFormat format = PluginFormat::Unknown)
{
    return PluginWrapper(EA::makeOwned<T>(), format);
}

template <typename T>
T& pluginOf(PluginWrapper& wrapper)
{
    return static_cast<T&>(wrapper.plugin());
}

Block ramp(float first)
{
    auto block = Block {};

    for (auto i = 0; i < blockSize; ++i)
        block[i] = first + static_cast<float>(i);

    return block;
}

bool equals(const Block& block, const Block& expected)
{
    return block == expected;
}

bool isSilent(const Block& block)
{
    for (auto sample: block)
        if (sample != 0.f)
            return false;

    return true;
}

template <typename Predicate>
bool pumpUntil(Predicate ready)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {5000});
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

std::string sessionDocument(float gain, const std::string& preset)
{
    auto source = makeWrapper();
    source.setParameter(0, gain);
    pluginOf<GainPlugin>(source).state.preset = preset;
    pluginOf<GainPlugin>(source).state.markChanged();
    return source.saveState(StateContext::Session);
}

void loadOffMessageThread(PluginWrapper& wrapper, const std::string& document)
{
    auto host = eacp::Threads::Thread(
        [&] { wrapper.loadState(document, StateContext::Session); });
    host.join();
}

auto tDescribeModule = test("Plugin/theModuleCreatesItsPlugins") = []
{
    auto module = describeModule();
    check(module.plugins.size() == 2);

    auto gain = PluginWrapper(module.plugins[0].create());
    check(gain.plugin().name() == "Gain");

    auto echo = PluginWrapper(module.plugins[1].create());
    check(echo.plugin().name() == "Synth");
    check(Module::lastCreated == &echo.plugin());
};

using MakeASound::FourCC;

static_assert(FourCC("aumu").toUint32() == 0x61756d75u);

auto tFourCCText = test("Plugin/aFourCCIsFourPrintableCharacters") = []
{
    check(FourCC::fromUint32(0x61756d75u) == FourCC("aumu"));
    check(FourCC::fromString("dls ") == FourCC("dls "));
    check(FourCC::fromString("Gain") == FourCC("Gain"));
    check(FourCC::fromString("    ") == FourCC("    "));
    check(FourCC::fromString("~!:/") == FourCC("~!:/"));

    check(!FourCC::fromString(""));
    check(!FourCC::fromString("Gai"));
    check(!FourCC::fromString("Gains"));
    check(!FourCC::fromString("Ga\x01n"));
    check(!FourCC::fromString("Gai\x7f"));
    check(!FourCC::fromString(std::string_view {"Ga\0n", 4}));
    check(!FourCC::fromString("G\xc3\xa9n"));
    check(!FourCC::fromString("\xa9Gai"));
};

auto tFourCCRoundTrip = test("Plugin/aFourCCRoundTripsThroughTextAndItsWord") = []
{
    for (auto text: {"Gain", "aufx", "dls ", "MaSo", "~!:/"})
    {
        auto code = FourCC::fromString(text);

        check(code.has_value());
        check(code->toString() == text);
        check(FourCC::fromUint32(code->toUint32()) == *code);
    }

    for (auto word: {0u, 0x01020304u, 0x7f8090ffu, 0xffffffffu})
    {
        auto code = FourCC::fromUint32(word);

        check(code.toUint32() == word);
        check(code.toString().size() == 4);
        check(!code.isPrintable());
    }

    check(FourCC::fromUint32(0x4d61536fu).toString() == "MaSo");
    check(FourCC().toString() == std::string(4, '\0'));
};

auto tAcceptsDeclared = test("Plugin/theDefaultAcceptsOnlyTheDeclaredLayout") = []
{
    auto wrapper = makeWrapper<SynthPlugin>();
    auto& plugin = wrapper.plugin();
    auto declared = plugin.getBusLayout();

    check(plugin.acceptsLayout(declared));

    auto mono = declared;
    mono.outputs[0].numChannels = 1;
    check(!plugin.acceptsLayout(mono));
    check(!wrapper.setLayout(mono));
    check(wrapper.busLayout() == declared);
};

auto tSetLayout = test("Plugin/setLayoutResizesTheContext") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    auto wide = BusLayout::stereoInOut();
    wide.outputs[0].numChannels = 1;
    check(!wrapper.setLayout(wide));

    auto withSidechain = BusLayout::stereoInOut();
    withSidechain.inputs.add({"Sidechain", 1});
    check(wrapper.setLayout(withSidechain));
    check(wrapper.busLayout() == withSidechain);

    wrapper.prepare(48000, blockSize);
    check(plugin.spec.layout == withSidechain);
    check(plugin.spec.sampleRate == 48000);
    check(plugin.spec.maxBlockSize == blockSize);

    wrapper.process();
    check(plugin.inputBuses == 2);
};

auto tFractionalRate = test("Plugin/prepareHandsThePluginTheRateUnrounded") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    wrapper.prepare(44055.94, blockSize);
    check(plugin.spec.sampleRate == 44055.94);
    check(plugin.spec.roundedSampleRate() == 44056);
};

auto tOfflinePrepare =
    test("Plugin/prepareHandsThePluginOfflineAndTheBlocksAgree") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    wrapper.prepare(48000, blockSize, true);
    check(plugin.spec.isOffline);
    wrapper.process();
    check(plugin.offline);

    wrapper.prepare(48000, blockSize);
    check(!plugin.spec.isOffline);
    wrapper.process();
    check(!plugin.offline);
};

auto tHostName = test("Plugin/theWrapperHandsThePluginTheHostName") = []
{
    auto wrapper = makeWrapper();
    check(wrapper.plugin().hostName().empty());

    wrapper.setHostName("Live");
    check(wrapper.plugin().hostName() == "Live");
};

// Declares a sidechain only as a VST3, as a JUCE plugin that asked
// PluginHostType for its wrapper type in its constructor's layout would.
struct FormatLayoutPlugin : Plugin
{
    std::string_view name() const override { return "Format Layout"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::stereoInOut();

        if (format() == PluginFormat::VST3)
            layout.inputs.add({"Sidechain", 1});

        return layout;
    }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}
};

auto tFormatFirst = test("Plugin/theFormatIsSetBeforeTheLayoutIsSampled") = []
{
    auto vst3 =
        PluginWrapper(EA::makeOwned<FormatLayoutPlugin>(), PluginFormat::VST3);
    check(vst3.plugin().format() == PluginFormat::VST3);
    check(vst3.busLayout().inputs.size() == 2);

    auto unknown = PluginWrapper(EA::makeOwned<FormatLayoutPlugin>());
    check(unknown.busLayout().inputs.size() == 1);
};

auto tProcessName = test("Plugin/hostProcessNameNamesThisExecutable") = []
{ check(hostProcessName() == "MakeASoundTests"); };

auto tParameterIds = test("Plugin/parametersCarryIdsAndHashedHostIds") = []
{
    auto wrapper = makeWrapper();
    auto& list = wrapper.plugin().parameters();

    check(list.size() == 5);
    check(list.entry(0).id == "Gain");
    check(list.entry(1).id == "Filter/Cutoff");
    check(list.entry(4).id == "Width");
    check(list.entry(4).sessionOnly);

    for (auto i = 0; i < list.size(); ++i)
    {
        check(list.entry(i).hostId == hostIdFor(list.entry(i).id));
        check(list.indexOfHostId(list.entry(i).hostId) == i);
    }
};

auto tByHostId = test("Plugin/setParameterByHostIdLandsAndIgnoresUnknownIds") = []
{
    auto wrapper = makeWrapper();
    auto& params = pluginOf<GainPlugin>(wrapper).params;

    wrapper.setParameterByHostId(hostIdFor("Mode"), 1.f);
    check(params.mode.getIndex() == 2);

    wrapper.setParameterByHostId(hostIdFor("Filter/Cutoff"), 0.f);
    check(near(params.filter.cutoff.get(), 20.f));

    auto& list = wrapper.plugin().parameters();
    auto before = Vector<float>();

    for (auto i = 0; i < list.size(); ++i)
        before.add(wrapper.getParameter(i));

    wrapper.setParameterByHostId(hostIdFor("nothing"), 1.f);

    for (auto i = 0; i < list.size(); ++i)
        check(wrapper.getParameter(i) == before[i]);
};

auto tByIndex = test("Plugin/parametersRoundTripByIndex") = []
{
    auto wrapper = makeWrapper();

    wrapper.setNormalizedParameter(0, 1.f);
    check(near(wrapper.getParameter(0), 12.f));
    check(near(wrapper.getNormalizedParameter(0), 1.f));

    wrapper.setParameter(0, -60.f);
    check(near(wrapper.getNormalizedParameter(0), 0.f));

    wrapper.setParameter(3, 1.f);
    check(pluginOf<GainPlugin>(wrapper).params.bypass.isOn());

    wrapper.setNormalizedParameter(-1, 1.f);
    wrapper.setNormalizedParameter(99, 1.f);
    wrapper.setParameter(99, 1.f);
    check(wrapper.getParameter(99) == 0.f);
    check(wrapper.getNormalizedParameter(-1) == 0.f);
    check(near(wrapper.getParameter(0), -60.f));
};

auto tHolds = test("Plugin/parameterHoldsNest") = []
{
    auto wrapper = makeWrapper();

    wrapper.holdParameter(1);
    wrapper.holdParameter(1);
    wrapper.releaseParameter(1);
    check(wrapper.isParameterHeld(1));

    wrapper.releaseParameter(1);
    check(!wrapper.isParameterHeld(1));

    wrapper.releaseParameter(1);
    wrapper.holdParameter(1);
    check(wrapper.isParameterHeld(1));
    check(!wrapper.isParameterHeld(0));

    wrapper.holdParameter(99);
    wrapper.releaseParameter(-1);
    check(!wrapper.isParameterHeld(99));
};

auto tHeldDropsHostWrites = test("Plugin/aHeldParameterDropsHostWrites") = []
{
    auto wrapper = makeWrapper();
    auto& params = pluginOf<GainPlugin>(wrapper).params;
    auto hostId = wrapper.plugin().parameters().entry(0).hostId;

    wrapper.holdParameter(0);
    wrapper.setNormalizedParameter(0, 1.f);
    wrapper.setParameter(0, -60.f);
    wrapper.setParameterByHostId(hostId, 1.f);
    check(near(params.gain.get(), 0.f));

    params.gain.setValue(-6.f);
    check(near(params.gain.get(), -6.f));

    wrapper.setParameter(1, 500.f);
    check(near(params.filter.cutoff.get(), 500.f));

    wrapper.releaseParameter(0);
    wrapper.setParameterByHostId(hostId, 1.f);
    check(near(params.gain.get(), 12.f));
};

auto tStateRoundTrip = test("Plugin/stateRoundTripsThroughTheWrapper") = []
{
    auto saved = makeWrapper();
    auto& source = pluginOf<GainPlugin>(saved);
    saved.setParameter(0, -6.f);
    saved.setParameter(2, 2.f);
    saved.setParameter(4, 0.9f);
    source.state.preset = "Loud";
    source.state.markChanged();

    auto session = saved.saveState(StateContext::Session);
    auto preset = saved.saveState(StateContext::Preset);

    auto loaded = makeWrapper();
    auto& target = pluginOf<GainPlugin>(loaded);
    loaded.loadState(session, StateContext::Session);

    check(near(target.params.gain.get(), -6.f));
    check(target.params.mode.getIndex() == 2);
    check(near(target.params.width.get(), 0.9f));
    check(target.state.preset == "Loud");

    auto fromPreset = makeWrapper();
    fromPreset.loadState(preset, StateContext::Preset);
    check(near(pluginOf<GainPlugin>(fromPreset).params.width.get(), 0.5f));
    check(pluginOf<GainPlugin>(fromPreset).state.preset == "Loud");
};

// Keeps a key that is not a parameter to a session, through isSession().
struct SessionKeyState : GainStateOf<GainParams>
{
    void reflect(Miro::Reflector& ref) override
    {
        GainStateOf::reflect(ref);

        if (ref.isLoading())
            loadedAsSession = isSession(ref);

        if (isSession(ref))
            ref["sample"](sample);
    }

    bool loadedAsSession = false;
    std::string sample = "Kick.wav";
};

struct SessionKeyPlugin : StatePlugin<SessionKeyState>
{
    std::string_view name() const override { return "Session Key"; }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}
};

// Every save and load StatePlugin routes, the off-thread snapshot included,
// hands the state the context it was given.
auto tStatePluginContext = test("Plugin/aStatePluginHandsItsStateTheContext") = []
{
    auto source = SessionKeyPlugin {};
    source.state.sample = "Snare.wav";
    source.state.markChanged();

    auto session = source.saveState(StateContext::Session);
    check(contains(session, R"("sample":"Snare.wav")"));
    check(!contains(source.saveState(StateContext::Preset), "sample"));

    check(contains(source.saveStateWithoutMessageThread(StateContext::Session),
                   R"("sample":"Snare.wav")"));
    check(!contains(source.saveStateWithoutMessageThread(StateContext::Preset),
                    "sample"));

    auto target = SessionKeyPlugin {};
    target.loadState(session, StateContext::Session);
    check(target.state.loadedAsSession);
    check(target.state.sample == "Snare.wav");

    target.state.sample = "Hat.wav";
    target.loadStateExceptParameters(session, StateContext::Preset);
    check(!target.state.loadedAsSession);
    check(target.state.sample == "Hat.wav");

    target.loadStateExceptParameters(session, StateContext::Session);
    check(target.state.loadedAsSession);
    check(target.state.sample == "Snare.wav");
};

auto tInsertedParameter =
    test("Plugin/aParameterInsertedMidListKeepsOlderIdsAndValues") = []
{
    auto older = makeWrapper();
    older.setParameter(0, -12.f);
    older.setParameter(1, 5000.f);
    older.setParameter(2, 1.f);
    older.setParameter(3, 1.f);

    auto newer = makeWrapper<NewerGainPlugin>();
    newer.loadState(older.saveState(StateContext::Session), StateContext::Session);

    auto& oldList = older.plugin().parameters();
    auto& newList = newer.plugin().parameters();
    check(newList.size() == oldList.size() + 1);

    for (const auto& entry: oldList)
    {
        auto index = newList.indexOfHostId(entry.hostId);
        check(index >= 0);
        check(newList.entry(index).id == entry.id);
        check(newer.getParameter(index) == entry.param->getValue());
    }

    check(near(pluginOf<NewerGainPlugin>(newer).params.drive.get(), 0.25f));
};

auto tDeferredLoad = test("Plugin/loadStateAppliesParametersNowAndTheRestLater") = []
{
    auto source = makeWrapper();
    source.setParameter(0, 6.f);
    pluginOf<GainPlugin>(source).state.preset = "Later";
    pluginOf<GainPlugin>(source).state.markChanged();
    auto document = source.saveState(StateContext::Session);

    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    auto host = eacp::Threads::Thread(
        [&] { wrapper.loadState(document, StateContext::Session); });
    host.join();

    check(near(plugin.params.gain.get(), 6.f));
    check(plugin.state.preset == "Init");

    check(pumpUntil([&] { return plugin.state.preset == "Later"; }));
};

auto tLoadPastTeardown = test("Plugin/aLoadQueuedPastTeardownDrops") = []
{
    auto document = makeWrapper().saveState(StateContext::Session);

    {
        auto wrapper = makeWrapper<CountingGainPlugin>();
        auto host = eacp::Threads::Thread(
            [&] { wrapper.loadState(document, StateContext::Session); });
        host.join();
    }

    eacp::Threads::runEventLoopFor(eacp::Time::MS {100});
    check(deferredLoads == 0);

    auto alive = makeWrapper<CountingGainPlugin>();
    auto host = eacp::Threads::Thread(
        [&] { alive.loadState(document, StateContext::Session); });
    host.join();

    check(pumpUntil([] { return deferredLoads == 1; }));
};

auto tTrackInfo = test("Plugin/trackInfoReachesThePluginOnTheMessageThread") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    check(!plugin.trackInfo().isValid);
    check(plugin.trackInfoChanges == 0);

    wrapper.setTrackInfo({.isValid = true, .name = "Lead Vocal", .index = 3});
    check(plugin.trackInfoChanges == 1);
    check(plugin.trackInfo().name == "Lead Vocal");
    check(plugin.trackInfo().index == 3);
    check(plugin.trackInfoHeard == plugin.trackInfo());

    // Off the message thread it is queued there.
    auto host = eacp::Threads::Thread(
        [&] { wrapper.setTrackInfo({.isValid = true, .name = "Bass"}); });
    host.join();
    check(plugin.trackInfo().name == "Lead Vocal");

    check(pumpUntil([&] { return plugin.trackInfoChanges == 2; }));
    check(plugin.trackInfo().name == "Bass");
    check(plugin.trackInfo().index == 0);
};

auto tTrackInfoPastTeardown = test("Plugin/trackInfoQueuedPastTeardownDrops") = []
{
    {
        auto wrapper = makeWrapper();
        auto host = eacp::Threads::Thread(
            [&] { wrapper.setTrackInfo({.isValid = true, .name = "Gone"}); });
        host.join();
    }

    // The queued call finds the wrapper gone and does nothing.
    eacp::Threads::runEventLoopFor(eacp::Time::MS {100});
};

auto tWriteBeforeDrain =
    test("Plugin/aParameterWrittenBeforeTheDeferredHalfSurvivesIt") = []
{
    auto document = sessionDocument(6.f, "Later");
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    loadOffMessageThread(wrapper, document);
    check(near(plugin.params.gain.get(), 6.f));

    wrapper.setParameter(0, -3.f);
    check(pumpUntil([&] { return plugin.state.preset == "Later"; }));
    check(near(plugin.params.gain.get(), -3.f));
};

auto tStaleQueuedLoad = test("Plugin/onlyTheLatestQueuedLoadRuns") = []
{
    auto first = sessionDocument(-6.f, "A");
    auto second = sessionDocument(3.f, "B");
    auto wrapper = makeWrapper<CountingGainPlugin>();
    auto& plugin = pluginOf<CountingGainPlugin>(wrapper);

    loadOffMessageThread(wrapper, first);
    loadOffMessageThread(wrapper, second);

    check(pumpUntil([&] { return plugin.state.preset == "B"; }));
    eacp::Threads::runEventLoopFor(eacp::Time::MS {50});

    check(plugin.deferredHere == 1);
    check(plugin.state.preset == "B");
    check(near(plugin.params.gain.get(), 3.f));
};

auto tQueuedBeforeMessageThreadLoad =
    test("Plugin/aLoadQueuedBeforeAMessageThreadLoadDrops") = []
{
    auto queued = sessionDocument(-6.f, "Queued");
    auto direct = sessionDocument(3.f, "Direct");
    auto wrapper = makeWrapper<CountingGainPlugin>();
    auto& plugin = pluginOf<CountingGainPlugin>(wrapper);

    loadOffMessageThread(wrapper, queued);
    wrapper.loadState(direct, StateContext::Session);
    check(plugin.state.preset == "Direct");

    eacp::Threads::runEventLoopFor(eacp::Time::MS {100});

    check(plugin.state.preset == "Direct");
    check(near(plugin.params.gain.get(), 3.f));
};

auto tSaveOffMessageThread =
    test("Plugin/saveStateOffTheMessageThreadNeverWaits") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    plugin.state.preset = "Snapshot";
    plugin.state.markChanged();
    wrapper.setParameter(0, 3.f);

    // Nothing pumps the message thread here, so a save that marshalled would hang.
    auto saved = std::string();
    auto done = eacp::Threads::BinarySemaphore();
    auto saving = eacp::Threads::Thread(
        [&]
        {
            saved = wrapper.saveState(StateContext::Session);
            done.release();
        });

    check(done.tryAcquireFor(eacp::Time::MS {5000}));
    saving.join();

    auto loaded = makeWrapper();
    loaded.loadState(saved, StateContext::Session);
    check(near(pluginOf<GainPlugin>(loaded).params.gain.get(), 3.f));
    check(pluginOf<GainPlugin>(loaded).state.preset == "Snapshot");
};

auto tPresetOffMessageThread =
    test("Plugin/aPresetSaveOffTheMessageThreadNeverWaits") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    plugin.state.preset = "Shared";
    plugin.state.markChanged();
    wrapper.setParameter(4, 0.9f);

    auto preset = std::string();
    auto session = std::string();
    auto done = eacp::Threads::BinarySemaphore();
    auto saving = eacp::Threads::Thread(
        [&]
        {
            preset = wrapper.saveState(StateContext::Preset);
            session = wrapper.saveState(StateContext::Session);
            done.release();
        });

    check(done.tryAcquireFor(eacp::Time::MS {5000}));
    saving.join();
    check(!contains(preset, "Width"));
    check(contains(preset, R"("preset":"Shared")"));
    check(contains(session, R"("Width":0.9)"));
};

auto tThrowingSave = test("Plugin/aThrowingMarshalledSaveReachesTheCaller") = []
{
    auto wrapper = makeWrapper<ThrowingPlugin>();

    auto caught = false;
    auto done = std::atomic<bool> {false};
    auto saving = eacp::Threads::Thread(
        [&]
        {
            try
            {
                wrapper.saveState(StateContext::Session);
            }
            catch (const std::runtime_error&)
            {
                caught = true;
            }

            done = true;
        });

    check(pumpUntil([&] { return done.load(); }));
    saving.join();
    check(caught);
};

auto tDetached = test("Plugin/busesAreDetachedAfterEveryBlock") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    wrapper.prepare(48000, blockSize);

    auto left = ramp(1.f);
    auto right = ramp(100.f);
    float* channels[] = {left.data(), right.data()};

    wrapper.bindInput(0, channels, 2, blockSize);
    wrapper.bindOutput(0, channels, 2, blockSize, channels, 2);
    wrapper.process();
    check(plugin.boundSamples == 4 * blockSize);

    left = ramp(1.f);
    right = ramp(100.f);
    wrapper.setParameter(0, 6.f);
    wrapper.process();

    check(plugin.boundSamples == 0);
    check(equals(left, ramp(1.f)));
    check(equals(right, ramp(100.f)));
};

auto tInPlace = test("Plugin/inPlaceBuffersAreNeitherCopiedNorZeroed") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    wrapper.prepare(48000, blockSize);

    auto left = ramp(1.f);
    auto right = ramp(100.f);
    float* channels[] = {left.data(), right.data()};

    wrapper.bindInput(0, channels, 2, blockSize);
    wrapper.bindOutput(0, channels, 2, blockSize, channels, 2);
    wrapper.setParameter(0, 20.f * std::log10(2.f));
    wrapper.process();

    check(equals(plugin.seenInput[0], ramp(1.f)));
    check(equals(plugin.seenInput[1], ramp(100.f)));
    check(equals(plugin.seenOutput[0], ramp(1.f)));
    check(equals(plugin.seenOutput[1], ramp(100.f)));
    check(near(left[3], 8.f));
    check(near(right[0], 200.f));
};

auto tSeparate = test("Plugin/separateBuffersCopyTheInputAcross") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    wrapper.prepare(48000, blockSize);

    auto inLeft = ramp(1.f);
    auto inRight = ramp(100.f);
    auto outLeft = ramp(-50.f);
    auto outRight = ramp(-50.f);
    const float* inputs[] = {inLeft.data(), inRight.data()};
    float* outputs[] = {outLeft.data(), outRight.data()};

    wrapper.bindInput(0, inputs, 2, blockSize);
    wrapper.bindOutput(0, outputs, 2, blockSize, inputs, 2);
    wrapper.process();

    check(equals(plugin.seenOutput[0], ramp(1.f)));
    check(equals(plugin.seenOutput[1], ramp(100.f)));
    check(equals(inLeft, ramp(1.f)));
};

auto tMonoIntoStereo = test("Plugin/aMonoInputFillsChannelZeroAndZeroesTheRest") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    auto input = ramp(1.f);
    auto outLeft = ramp(-50.f);
    auto outRight = ramp(-50.f);
    const float* inputs[] = {input.data()};
    float* outputs[] = {outLeft.data(), outRight.data()};

    wrapper.bindInput(0, inputs, 1, blockSize);
    wrapper.bindOutput(0, outputs, 2, blockSize, inputs, 1);
    wrapper.process();

    check(equals(plugin.seenOutput[0], ramp(1.f)));
    check(isSilent(plugin.seenOutput[1]));
};

auto tAliasedMono = test("Plugin/anAliasedMonoInputSurvivesAWiderOutput") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = pluginOf<GainPlugin>(wrapper);

    auto left = ramp(1.f);
    auto right = ramp(100.f);
    const float* inputs[] = {left.data()};
    float* outputs[] = {left.data(), right.data()};

    wrapper.bindInput(0, inputs, 1, blockSize);
    wrapper.bindOutput(0, outputs, 2, blockSize, inputs, 1);
    wrapper.process();

    check(equals(plugin.seenInput[0], ramp(1.f)));
    check(equals(plugin.seenOutput[0], ramp(1.f)));
    check(isSilent(plugin.seenOutput[1]));
};

auto tNoMatchingInput = test("Plugin/anOutputWithNoInputIsZeroed") = []
{
    auto wrapper = makeWrapper<SynthPlugin>();
    auto& plugin = pluginOf<SynthPlugin>(wrapper);
    plugin.params.level.setValue(0.f);

    auto left = ramp(1.f);
    auto right = ramp(100.f);
    float* outputs[] = {left.data(), right.data()};

    wrapper.bindOutput(0, outputs, 2, blockSize);
    wrapper.process();

    check(isSilent(left));
    check(isSilent(right));
};

auto tMidiSorted = test("Plugin/midiInArrivesSortedAndStable") = []
{
    auto wrapper = makeWrapper<SynthPlugin>();
    auto& plugin = pluginOf<SynthPlugin>(wrapper);

    wrapper.clearMidi();
    check(wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 60, 1.f, 10)));
    check(wrapper.pushMidiIn(0, MIDI::Event::noteOff(0, 62, 0.f, 3)));
    check(wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 62, 1.f, 3)));
    check(wrapper.pushMidiIn(0, MIDI::Event::controlChange(0, 1, 0.5f, 0)));
    check(!wrapper.pushMidiIn(1, MIDI::Event::noteOn(0, 60, 1.f)));
    check(!wrapper.pushMidiIn(-1, MIDI::Event::noteOn(0, 60, 1.f)));

    wrapper.sortMidiInByOffset();
    wrapper.process();

    check(plugin.numEvents == 4);
    check(plugin.events[0].isControlChange());
    check(plugin.events[1].isNoteOff());
    check(plugin.events[2].isNoteOn() && plugin.events[2].sampleOffset == 3);
    check(plugin.events[3].isNoteOn() && plugin.events[3].sampleOffset == 10);
};

auto tMidiCapacity = test("Plugin/pushMidiInDropsPastCapacity") = []
{
    auto wrapper = makeWrapper<SynthPlugin>();
    auto accepted = 0;

    for (auto i = 0; i <= ProcessContext::defaultMidiCapacity; ++i)
        accepted += wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 60, 1.f)) ? 1 : 0;

    check(accepted == ProcessContext::defaultMidiCapacity);
};

bool sameChange(const ParameterChange& change,
                int index,
                int offset,
                int ramp,
                float value,
                float previous)
{
    return change.index == index && change.sampleOffset == offset
           && change.rampSamples == ramp && near(change.value, value)
           && near(change.previousValue, previous);
}

// One block as an adapter drives one, after its pushes.
void runAutomatedBlock(PluginWrapper& wrapper, int numSamples = blockSize)
{
    wrapper.applyParameterChanges(numSamples);
    wrapper.process();
}

auto tParamIndex = test("Plugin/aParameterKnowsItsIndex") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    const auto& list = wrapper.plugin().parameters();
    auto& params = pluginOf<AutomationPlugin>(wrapper).params;

    for (auto i = 0; i < list.size(); ++i)
        check(list[i].index() == i);

    check(params.level.index() == 2);
    check(list[list.bypassIndex()].index() == 3);
    check(FloatParam("Loose", 0.f, 1.f, 0.f).index() == -1);
};

auto tChangesSorted = test("Plugin/parameterChangesArriveSortedWithTheirStart") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    check(wrapper.pushParameterChange(0, 40, 0.8f));
    check(wrapper.pushParameterChange(0, 10, 0.4f));
    check(wrapper.pushParameterChange(2, 10, 1.f));
    check(wrapper.pushParameterChange(0, 10, 0.6f));
    check(!wrapper.pushParameterChange(-1, 0, 0.5f));
    check(!wrapper.pushParameterChange(99, 0, 0.5f));

    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 4);
    check(sameChange(plugin.changes[0], 0, 10, 0, 0.4f, 0.f));
    check(sameChange(plugin.changes[1], 2, 10, 0, 1.f, 0.5f));
    check(sameChange(plugin.changes[2], 0, 10, 0, 0.6f, 0.4f));
    check(sameChange(plugin.changes[3], 0, 40, 0, 0.8f, 0.6f));
    check(near(plugin.amountSeen, 0.8f));
    check(near(plugin.params.level.get(), 1.f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
    check(near(plugin.params.amount.get(), 0.8f));
};

auto tChangesClamped =
    test("Plugin/parameterChangeOffsetsAreClampedIntoTheBlock") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, 500, 0.4f);
    wrapper.pushParameterChange(0, -5, 0.2f);
    runAutomatedBlock(wrapper);

    // A step before the block is already in effect at sample 0.
    check(plugin.numChanges == 2);
    check(sameChange(plugin.changes[0], 0, 0, 0, 0.2f, 0.2f));
    check(sameChange(plugin.changes[1], 0, blockSize - 1, 0, 0.4f, 0.2f));
};

auto tRampTrimmed = test("Plugin/aRampThatBeganBeforeTheBlockIsTrimmed") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, -10, 1.f, 20);
    wrapper.pushParameterChange(2, -30, 0.8f, 20);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 2);
    check(sameChange(plugin.changes[0], 0, 0, 10, 1.f, 0.5f));
    check(near(plugin.changes[0].valueAt(10), 1.f));
    check(sameChange(plugin.changes[1], 2, 0, 0, 0.8f, 0.8f));
    check(near(plugin.amountSeen, 1.f));
};

auto tRampPastBlock = test("Plugin/aRampStartingPastTheBlockStartsAtItsEnd") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, 100, 1.f, 50);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 1);
    check(sameChange(plugin.changes[0], 0, blockSize - 1, 50, 1.f, 0.f));
    check(near(plugin.amountSeen, 0.02f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 1);
    check(sameChange(plugin.changes[0], 0, 0, 49, 1.f, 0.02f));
};

auto tSteppedSnapped = test("Plugin/aSteppedParameterChangeIsSnapped") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(1, 4, 0.3f);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 1);
    check(sameChange(plugin.changes[0], 1, 4, 0, 0.25f, 0.f));
    check(plugin.params.mode.getIndex() == 1);
};

auto tRampCarried = test("Plugin/aRampPastTheBlockIsCarriedIntoTheNext") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    check(wrapper.pushParameterChange(0, 32, 1.f, 64));
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 1);
    check(sameChange(plugin.changes[0], 0, 32, 64, 1.f, 0.f));
    check(near(plugin.amountSeen, 0.5f));

    wrapper.applyParameterChanges(blockSize);
    check(wrapper.appliedParameters().size() == 1);
    check(wrapper.appliedParameters()[0] == 0);
    wrapper.process();

    check(plugin.numChanges == 1);
    check(sameChange(plugin.changes[0], 0, 0, 32, 1.f, 0.5f));
    check(near(plugin.amountSeen, 1.f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
};

auto tRampSuperseded = test("Plugin/aLaterChangeSupersedesACarriedRamp") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, 0, 1.f, 2 * blockSize);
    runAutomatedBlock(wrapper);
    check(near(plugin.amountSeen, 0.5f));

    wrapper.pushParameterChange(0, 16, 0.2f);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 2);
    check(sameChange(plugin.changes[0], 0, 0, blockSize, 1.f, 0.5f));
    check(sameChange(plugin.changes[1], 0, 16, 0, 0.2f, 0.625f));
    check(near(plugin.amountSeen, 0.2f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
};

auto tRampHeld = test("Plugin/aHeldParameterDropsPushesAndCarriedRamps") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, 0, 1.f, 2 * blockSize);
    runAutomatedBlock(wrapper);

    wrapper.holdParameter(0);
    check(!wrapper.pushParameterChange(0, 8, 0.9f));
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.5f));

    wrapper.releaseParameter(0);
    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.5f));
};

auto tChangesOverflow = test("Plugin/aFullChangeListStillLandsTheLastValue") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);
    auto capacity = ProcessContext::defaultParameterChangeCapacity;
    auto accepted = 0;

    // The amount's ramp would carry, but the dropped push's value wins.
    check(wrapper.pushParameterChange(0, 0, 1.f, 10 * blockSize));

    for (auto i = 1; i < capacity; ++i)
        accepted += wrapper.pushParameterChange(2, i % blockSize, 0.1f) ? 1 : 0;

    check(accepted == capacity - 1);
    check(!wrapper.pushParameterChange(0, 5, 0.75f));
    check(!wrapper.pushParameterChange(2, 5, 0.3f));

    runAutomatedBlock(wrapper);

    check(plugin.totalChanges == capacity);
    check(near(plugin.amountSeen, 0.75f));
    check(near(plugin.params.level.get(), 0.3f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.75f));
};

auto tChangesFlushed = test("Plugin/aZeroLengthApplyCompletesEveryChange") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, 10, 1.f, 1000);
    wrapper.pushParameterChange(2, 3, 0.1f);
    wrapper.applyParameterChanges(0);

    check(near(plugin.params.amount.get(), 1.f));
    check(near(plugin.params.level.get(), 0.1f));

    runAutomatedBlock(wrapper);
    check(plugin.processed == 1);
    check(plugin.numChanges == 0);
};

auto tNoPushes = test("Plugin/aBlockWithoutPushesLeavesTheValues") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.setNormalizedParameter(0, 0.3f);
    wrapper.process();

    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.3f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
    check(wrapper.appliedParameters().empty());
    check(near(plugin.amountSeen, 0.3f));
};

// A block whose amount ramp from 0 to 1 runs two blocks: half way at its end.
void carryAmountRamp(PluginWrapper& wrapper)
{
    wrapper.pushParameterChange(0, 0, 1.f, 2 * blockSize);
    runAutomatedBlock(wrapper);
    check(near(wrapper.getNormalizedParameter(0), 0.5f));
}

auto tCarryAfterWrite = test("Plugin/aWriteBetweenBlocksEndsACarriedRamp") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    carryAmountRamp(wrapper);
    wrapper.setNormalizedParameter(0, 0.2f);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.2f));
};

auto tCarryAfterLoad = test("Plugin/aLoadBetweenBlocksEndsACarriedRamp") = []
{
    auto source = makeWrapper<AutomationPlugin>();
    pluginOf<AutomationPlugin>(source).params.amount.setValue(0.3f);
    auto document = source.saveState(StateContext::Session);

    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    carryAmountRamp(wrapper);
    wrapper.loadState(document, StateContext::Session);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.3f));
};

auto tCarryAcrossLayout = test("Plugin/aNewLayoutLandsACarriedRampOnItsTarget") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    carryAmountRamp(wrapper);
    check(wrapper.setLayout(wrapper.busLayout()));
    check(near(plugin.params.amount.get(), 1.f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 1.f));
};

auto tCarryAcrossReset = test("Plugin/aResetLandsACarriedRampOnItsTarget") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    carryAmountRamp(wrapper);
    wrapper.reset();
    check(near(plugin.params.amount.get(), 1.f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
};

auto tHoldBeforeApply = test("Plugin/aHoldBetweenPushAndApplyDropsThePush") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    check(wrapper.pushParameterChange(0, 5, 0.9f));
    wrapper.holdParameter(0);
    runAutomatedBlock(wrapper);
    wrapper.releaseParameter(0);

    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 0.f));
    check(wrapper.appliedParameters().empty());
};

auto tTwoCarries = test("Plugin/twoParametersCarryTogether") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    wrapper.pushParameterChange(0, 0, 1.f, 2 * blockSize);
    wrapper.pushParameterChange(2, 0, 0.f, 2 * blockSize);
    runAutomatedBlock(wrapper);
    runAutomatedBlock(wrapper);

    check(plugin.numChanges == 2);
    check(sameChange(plugin.changes[0], 0, 0, blockSize, 1.f, 0.5f));
    check(sameChange(plugin.changes[1], 2, 0, blockSize, 0.f, 0.25f));
    check(near(plugin.amountSeen, 1.f));
    check(near(plugin.params.level.get(), 0.f));
};

auto tCarryEndsOnBoundary = test("Plugin/aCarryEndingOnTheBlockBoundaryStops") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    carryAmountRamp(wrapper);
    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 1);
    check(near(plugin.amountSeen, 1.f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 0);
};

auto tApplyTwice = test("Plugin/aSecondApplyInABlockDoesNothing") = []
{
    auto wrapper = makeWrapper<AutomationPlugin>();
    auto& plugin = pluginOf<AutomationPlugin>(wrapper);

    check(wrapper.pushParameterChange(0, 0, 1.f, 2 * blockSize));
    check(wrapper.pushParameterChange(2, 10, 0.4f));
    wrapper.applyParameterChanges(blockSize);
    check(!wrapper.pushParameterChange(2, 20, 0.9f));
    wrapper.applyParameterChanges(blockSize);
    wrapper.process();

    check(plugin.numChanges == 2);
    check(sameChange(plugin.changes[1], 2, 10, 0, 0.4f, 0.5f));
    check(near(plugin.amountSeen, 0.5f));
    check(near(plugin.params.level.get(), 0.4f));

    runAutomatedBlock(wrapper);
    check(plugin.numChanges == 1);
    check(near(plugin.amountSeen, 1.f));
};

auto tMidiOut = test("Plugin/midiOutIsClearedEveryBlockAndReadable") = []
{
    auto wrapper = makeWrapper<SynthPlugin>();
    auto& plugin = pluginOf<SynthPlugin>(wrapper);

    wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 60, 1.f));
    wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 64, 1.f));
    wrapper.process();

    check(plugin.midiOutWasEmpty);
    check(wrapper.midiOut().size() == 1);
    check(wrapper.midiOut()[0].size() == 2);

    // The adapter forgot clearMidi(): the in bus still holds both events, but the
    // out bus starts empty anyway.
    wrapper.process();
    check(plugin.midiOutWasEmpty);
    check(wrapper.midiOut()[0].size() == 2);

    wrapper.clearMidi();
    wrapper.process();
    check(wrapper.midiOut()[0].empty());
};

auto tReset = test("Plugin/resetReachesThePlugin") = []
{
    auto wrapper = makeWrapper();
    wrapper.reset();
    wrapper.reset();
    check(pluginOf<GainPlugin>(wrapper).resets == 2);
};

auto tPlayhead = test("Plugin/thePlayheadReachesTheContext") = []
{
    auto wrapper = makeWrapper();
    auto playhead = Playhead {};
    playhead.isValid = true;
    playhead.isPlaying = true;
    playhead.bpm = 97.0;
    playhead.sampleTime = 4800;

    wrapper.setPlayhead(playhead);
    wrapper.process();

    auto& seen = pluginOf<GainPlugin>(wrapper).playhead;
    check(seen.isValid && seen.isPlaying);
    check(seen.bpm == 97.0);
    check(seen.sampleTime == 4800);
};

auto tDefaults = test("Plugin/latencyAndTailDefaultToNone") = []
{
    auto wrapper = makeWrapper();
    check(wrapper.plugin().latencySamples() == 0);
    check(wrapper.plugin().tailSamples() == 0);
    check(!wrapper.plugin().takeLatencyChanged());
};

auto tFormat = test("Plugin/theFormatIsVisibleFromPrepareOn") = []
{
    auto wrapper = makeWrapper(PluginFormat::VST3);
    auto& plugin = pluginOf<GainPlugin>(wrapper);
    wrapper.prepare(44100, blockSize);

    check(plugin.formatAtConstruction == PluginFormat::Unknown);
    check(plugin.formatAtPrepare == PluginFormat::VST3);
    check(plugin.format() == PluginFormat::VST3);
};

auto tListener = test("Plugin/hostNotificationsReachTheListener") = []
{
    auto wrapper = makeWrapper();
    auto& plugin = wrapper.plugin();

    plugin.notifyHostLatencyChanged();
    plugin.notifyHostTailChanged();

    auto listener = RecordingListener {};
    plugin.setHostEditListener(&listener);
    plugin.notifyHostLatencyChanged();
    check(listener.tail == 0);
    plugin.notifyHostTailChanged();
    plugin.notifyHostParameterInfoChanged();
    plugin.notifyHostParameterInfoChanged();

    check(plugin.hostEditListener() == &listener);
    check(listener.latency == 1);
    check(listener.tail == 1);
    check(listener.info == 2);
};

// The bypass PluginWrapper adds to an effect that declares none.

void setBypass(PluginWrapper& wrapper, bool on)
{
    wrapper.setNormalizedParameter(wrapper.plugin().parameters().bypassIndex(),
                                   on ? 1.f : 0.f);
}

bool isBypassed(const PluginWrapper& wrapper)
{
    return wrapper.getParameter(wrapper.plugin().parameters().bypassIndex()) > 0.5f;
}

// The host side of a LatentEffect block: separate main buffers or one shared
// pair, and an aux output that starts every block holding -3.
struct LatentHost
{
    void block(PluginWrapper& wrapper, bool inPlace = false)
    {
        if (inPlace)
            out = in;

        const float* inputs[] = {in[0].data(), in[1].data()};
        float* outputs[] = {out[0].data(), out[1].data()};
        float* auxes[] = {aux[0].data(), aux[1].data()};
        const float* const* source = inPlace ? outputs : inputs;

        aux[0].fill(-3.f);
        aux[1].fill(-3.f);

        wrapper.bindInput(0, source, 2, blockSize);
        wrapper.bindOutput(0, outputs, 2, blockSize, source, 2);
        wrapper.bindOutput(1, auxes, 2, blockSize);
        wrapper.process();
    }

    std::array<Block, 2> in {};
    std::array<Block, 2> out {};
    std::array<Block, 2> aux {};
};

Block filled(float value)
{
    auto block = Block {};
    block.fill(value);
    return block;
}

// A plugin that saves nothing, recording the document its load is handed.
struct StatelessEffect : Plugin
{
    std::string_view name() const override { return "Stateless"; }
    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    void loadState(std::string_view data, StateContext) override
    {
        loaded = std::string(data);
    }

    std::string loaded = "unset";
};

// A plugin that sets its parameter list a second time, after the wrapper.
struct RebuildingEffect : Plugin
{
    RebuildingEffect() { rebuild(); }

    void rebuild() { setParameters(ParameterList {params}); }

    std::string_view name() const override { return "Rebuilding"; }
    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    LatentParams params;
};

// A bypass of its own: every output 3.
struct OwnBypassEffect : LatentEffect
{
    void processBypassed(ProcessContext& context) noexcept override
    {
        for (auto& output: context.outputs)
            output.fill(3.f);
    }
};

// MakeASound's own identity and a JUCE port's, for the added bypass's rule.
constexpr auto nativeIdentity = ParameterIdentity {};
constexpr auto juceIdentity = policyFor(IdScheme::JUCE, {}).parameters;
constexpr auto juceLegacyIdentity =
    policyFor(IdScheme::JUCELegacyIndex, {}).parameters;

auto tAddedBypass = test("Plugin/anEffectWithoutABypassGetsOneOfItsOwn") = []
{
    auto fresh = LatentEffect {};
    check(fresh.parameters().bypassIndex() < 0);
    check(PluginWrapper::addsBypass(fresh, nativeIdentity));

    auto wrapper = makeWrapper<LatentEffect>();
    const auto& list = wrapper.plugin().parameters();
    auto index = list.bypassIndex();

    check(list.size() == 2);
    check(list.indexOf("Gain") == 0);
    check(index == 1);

    const auto& entry = list.entry(index);
    check(entry.id == "__bypass");
    check(entry.displayName == "Bypass");
    check(entry.bypass);
    check(entry.sessionOnly);
    check(entry.groups.empty());
    check(list.isHostExposed(index));
    check(list[index].isBypass());
    check(list[index].numSteps() == 1);
    check(entry.hostId == hostIdFor("__bypass"));
    check(list.indexOfHostId(entry.hostId) == index);

    // Clear of the ids VST3's MIDI controller shadow parameters use.
    check((entry.hostId & 0x7fff0000u) != 0x7fff0000u);

    check(!isBypassed(wrapper));
    wrapper.holdParameter(index);
    check(wrapper.isParameterHeld(index));
};

auto tNoAddedBypass = test("Plugin/aPluginWithABypassOrNoInputGetsNoneAdded") = []
{
    auto gain = makeWrapper<GainPlugin>();
    auto& params = pluginOf<GainPlugin>(gain).params;
    check(gain.plugin().parameters().indexOf("__bypass") < 0);
    check(gain.plugin().parameters().bypassIndex()
          == gain.plugin().parameters().indexOf(&params.bypass));
    check(!PluginWrapper::addsBypass(gain.plugin(), nativeIdentity));
    check(!PluginWrapper::addsBypass(gain.plugin(), juceIdentity));

    auto synth = makeWrapper<SynthPlugin>();
    check(synth.plugin().parameters().indexOf("__bypass") < 0);
    check(synth.plugin().parameters().bypassIndex() < 0);
    check(synth.plugin().parameters().size() == 1);
    check(!PluginWrapper::addsBypass(synth.plugin(), nativeIdentity));

    // A JUCE port's instrument gets one, as JUCE's wrappers give it one; a Tamber
    // Plug port's keeps the native rule.
    check(PluginWrapper::addsBypass(synth.plugin(), juceIdentity));
    check(PluginWrapper::addsBypass(synth.plugin(), juceLegacyIdentity));
    check(!PluginWrapper::addsBypass(
        synth.plugin(), policyFor(IdScheme::TamberPlug, {}).parameters));
};

// A JUCE port's instrument: no main input, so the bypass has nothing to delay
// and fades to silence, while MIDI still passes through.
auto tInstrumentBypass =
    test("Plugin/aJuceInstrumentsAddedBypassSilencesAndPassesMidi") = []
{
    auto wrapper = PluginWrapper(
        EA::makeOwned<SynthPlugin>(), PluginFormat::Unknown, juceIdentity);
    const auto& list = wrapper.plugin().parameters();
    check(list.size() == 2);
    check(list.bypassIndex() == 1);
    check(list.entry(1).addedBypass);
    wrapper.prepare(48000, blockSize);

    auto out = std::array<Block, 2> {};
    auto block = [&]
    {
        float* outputs[] = {out[0].data(), out[1].data()};
        wrapper.clearMidi();
        wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 60, 1.f, 9));
        wrapper.bindOutput(0, outputs, 2, blockSize);
        wrapper.process();
    };

    block();
    check(out[0] == filled(0.5f));
    check(wrapper.midiOut()[0].size() == 1);

    // 10 ms at 48 kHz is 480 samples, over by the eighth block.
    setBypass(wrapper, true);
    block();
    check(out[0][0] < 0.5f && out[0][0] > 0.49f);
    check(out[0][blockSize - 1] > 0.f && out[0][blockSize - 1] < 0.5f);
    check(wrapper.midiOut()[0].size() == 1);

    for (auto b = 0; b < 8; ++b)
        block();

    check(isSilent(out[0]));
    check(isSilent(out[1]));
    check(wrapper.midiOut()[0].size() == 1);
    check(wrapper.midiOut()[0][0].sampleOffset == 9);

    setBypass(wrapper, false);

    for (auto b = 0; b < 9; ++b)
        block();

    check(out[0] == filled(0.5f));
    check(out[1] == filled(0.5f));
};

// An effect that declines the added bypass.
struct NoHostBypassEffect : LatentEffect
{
    bool wantsHostBypass() const override { return false; }
};

auto tBypassOptOut = test("Plugin/anEffectCanDeclineTheAddedBypass") = []
{
    auto fresh = NoHostBypassEffect {};
    check(!PluginWrapper::addsBypass(fresh, nativeIdentity));
    check(!PluginWrapper::addsBypass(fresh, juceIdentity));

    auto wrapper = makeWrapper<NoHostBypassEffect>();
    const auto& list = wrapper.plugin().parameters();

    check(list.size() == 1);
    check(list.bypassIndex() < 0);
    check(list.indexOf("__bypass") < 0);
    check(!contains(wrapper.saveState(StateContext::Session), "__bypass"));
};

auto tBypassDelayed = test("Plugin/theAddedBypassDelaysTheInputByTheLatency") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    auto& plugin = pluginOf<LatentEffect>(wrapper);
    plugin.latency = 5;
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    auto host = LatentHost {};
    host.in = {ramp(1.f), ramp(100.f)};
    host.block(wrapper);

    check(plugin.processed == 0);
    check(plugin.bypassed == 1);

    for (auto i = 0; i < blockSize; ++i)
    {
        check(host.out[0][i] == (i < 5 ? 0.f : 1.f + static_cast<float>(i - 5)));
        check(host.out[1][i] == (i < 5 ? 0.f : 100.f + static_cast<float>(i - 5)));
    }

    check(isSilent(host.aux[0]));
    check(isSilent(host.aux[1]));

    host.in = {ramp(1000.f), ramp(2000.f)};
    host.block(wrapper);

    for (auto i = 0; i < 5; ++i)
        check(host.out[0][i] == static_cast<float>(blockSize - 5 + i + 1));

    check(host.out[0][5] == 1000.f);
    check(host.out[1][5] == 2000.f);
};

auto tBypassInPlace = test("Plugin/theAddedBypassDelaysInPlace") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    pluginOf<LatentEffect>(wrapper).latency = 3;
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    auto host = LatentHost {};
    host.in = {ramp(1.f), ramp(100.f)};
    host.block(wrapper, true);

    check(host.out[0][2] == 0.f);
    check(host.out[0][3] == 1.f);
    check(host.out[1][blockSize - 1] == 100.f + static_cast<float>(blockSize - 4));
};

auto tBypassMidi = test("Plugin/theAddedBypassPassesMidiThrough") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    wrapper.prepare(48000, blockSize);
    auto host = LatentHost {};

    auto sendNotes = [&]
    {
        wrapper.clearMidi();
        wrapper.pushMidiIn(0, MIDI::Event::noteOn(0, 60, 1.f, 9));
        wrapper.pushMidiIn(0, MIDI::Event::noteOff(0, 60, 0.f, 3));
        wrapper.sortMidiInByOffset();
        host.block(wrapper);
    };

    sendNotes();
    check(wrapper.midiOut()[0].empty());

    setBypass(wrapper, true);
    wrapper.reset();
    sendNotes();

    const auto& out = wrapper.midiOut()[0];
    check(out.size() == 2);
    check(out[0].sampleOffset == 3);
    check(out[1].sampleOffset == 9);
};

auto tBypassFades = test("Plugin/togglingTheAddedBypassCrossfadesAndResumes") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    auto& plugin = pluginOf<LatentEffect>(wrapper);
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    auto host = LatentHost {};
    host.in = {filled(1.f), filled(1.f)};
    host.block(wrapper);
    check(host.out[0] == filled(1.f));
    check(plugin.processed == 0);

    // 10 ms at 48 kHz is 480 samples: the first block starts the fade, both
    // sides running, and the eighth ends it.
    setBypass(wrapper, false);
    host.block(wrapper);
    check(plugin.processed == 1);
    check(plugin.bypassed == 2);
    check(host.out[0][0] > 1.f && host.out[0][0] < 1.01f);

    for (auto i = 1; i < blockSize; ++i)
        check(host.out[0][i] > host.out[0][i - 1]);

    check(host.out[0][blockSize - 1] < 2.f);
    check(host.aux[0][blockSize - 1] > 0.f && host.aux[0][blockSize - 1] < 7.f);

    for (auto b = 0; b < 7; ++b)
        host.block(wrapper);

    check(host.out[0][blockSize - 1] == 2.f);
    check(plugin.bypassed == 9);

    host.block(wrapper);
    check(host.out[0] == filled(2.f));
    check(host.aux[0] == filled(7.f));
    check(plugin.bypassed == 9);

    setBypass(wrapper, true);
    host.block(wrapper);
    check(host.out[0][0] < 2.f && host.out[0][0] > 1.99f);
    check(host.out[0][blockSize - 1] > 1.f);

    for (auto b = 0; b < 8; ++b)
        host.block(wrapper);

    check(host.out[0] == filled(1.f));
    check(isSilent(host.aux[0]));
    check(plugin.processed == 9 + 1 + 8 - 1);
};

auto tFractionalFade = test("Plugin/theAddedBypassFadesAtAFractionalRate") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    setBypass(wrapper, true);

    // 10 ms at 47952.05 Hz is 479.52 samples, so the eighth block of 64 still
    // ends the fade.
    wrapper.prepare(47952.05, blockSize);

    auto host = LatentHost {};
    host.in = {filled(1.f), filled(1.f)};
    host.block(wrapper);
    check(host.out[0] == filled(1.f));

    setBypass(wrapper, false);

    for (auto b = 0; b < 7; ++b)
        host.block(wrapper);

    check(host.out[0][blockSize - 1] < 2.f);

    host.block(wrapper);
    check(host.out[0][blockSize - 1] == 2.f);
};

auto tBypassReset = test("Plugin/resetEndsAnAddedBypassFade") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    auto& plugin = pluginOf<LatentEffect>(wrapper);
    wrapper.prepare(48000, blockSize);

    auto host = LatentHost {};
    host.in = {filled(1.f), filled(1.f)};
    host.block(wrapper);

    setBypass(wrapper, true);
    wrapper.reset();
    host.block(wrapper);

    check(host.out[0] == filled(1.f));
    check(plugin.processed == 1);
};

auto tBypassSession = test("Plugin/theAddedBypassIsSavedInASessionOnly") = []
{
    auto source = makeWrapper<LatentEffect>();
    setBypass(source, true);
    source.setParameter(0, 3.f);

    auto session = source.saveState(StateContext::Session);
    auto preset = source.saveState(StateContext::Preset);
    check(contains(session, "__bypass"));
    check(!contains(preset, "__bypass"));

    auto target = makeWrapper<LatentEffect>();
    target.loadState(session, StateContext::Session);
    check(isBypassed(target));
    check(near(target.getParameter(0), 3.f));

    target.loadState(preset, StateContext::Preset);
    check(isBypassed(target));

    // A session from before the key, or from a plugin that had none, means off.
    target.loadState(preset, StateContext::Session);
    check(!isBypassed(target));

    // Loaded off the message thread like any parameter.
    loadOffMessageThread(target, session);
    check(isBypassed(target));
};

auto tBypassStateless = test("Plugin/aStatelessEffectKeepsItsBypassUnseen") = []
{
    auto source = makeWrapper<StatelessEffect>();
    setBypass(source, true);

    auto session = source.saveState(StateContext::Session);
    check(contains(session, "__bypass"));
    check(source.saveState(StateContext::Preset).empty());

    auto target = makeWrapper<StatelessEffect>();
    target.loadState(session, StateContext::Session);

    check(isBypassed(target));
    check(pluginOf<StatelessEffect>(target).loaded.empty());
};

auto tBypassStripped = test("Plugin/thePluginNeverSeesTheAddedBypassKey") = []
{
    auto wrapper = makeWrapper<StatelessEffect>();
    auto& plugin = pluginOf<StatelessEffect>(wrapper);

    wrapper.loadState(R"({"__bypass": true, "x": 1})", StateContext::Session);
    check(isBypassed(wrapper));
    check(contains(plugin.loaded, "\"x\""));
    check(!contains(plugin.loaded, "__bypass"));

    // A preset's key is taken out too, and moves nothing.
    wrapper.loadState(R"({"__bypass": false, "x": 2})", StateContext::Preset);
    check(isBypassed(wrapper));
    check(!contains(plugin.loaded, "__bypass"));

    // Not JSON: handed over untouched.
    wrapper.loadState("raw bytes", StateContext::Session);
    check(plugin.loaded == "raw bytes");
    check(isBypassed(wrapper));
};

auto tBypassRebuilt =
    test("Plugin/settingTheParametersAgainKeepsTheAddedBypass") = []
{
    auto wrapper = makeWrapper<RebuildingEffect>();
    auto& plugin = pluginOf<RebuildingEffect>(wrapper);
    plugin.rebuild();

    const auto& list = plugin.parameters();
    check(list.size() == 2);
    check(list.bypassIndex() == 1);
    check(list.entry(1).id == "__bypass");

    setBypass(wrapper, true);
    check(isBypassed(wrapper));
};

auto tBypassOverride = test("Plugin/processBypassedCanBeOverridden") = []
{
    auto wrapper = makeWrapper<OwnBypassEffect>();
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    auto host = LatentHost {};
    host.in = {ramp(1.f), ramp(100.f)};
    host.block(wrapper);

    check(host.out[0] == filled(3.f));
    check(host.aux[1] == filled(3.f));
};

auto tBypassGrows = test("Plugin/aLatencyThatGrowsWidensTheAddedBypassDelay") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    auto& plugin = pluginOf<LatentEffect>(wrapper);
    plugin.latency = 2;
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    plugin.latency = 200;
    plugin.notifyHostLatencyChanged();

    auto host = LatentHost {};
    auto heard = std::vector<float>();

    for (auto b = 0; b < 5; ++b)
    {
        host.in[0] = ramp(1.f + static_cast<float>(b * blockSize));
        host.block(wrapper);
        heard.insert(heard.end(), host.out[0].begin(), host.out[0].end());
    }

    for (auto k = 0; k < static_cast<int>(heard.size()); ++k)
        check(heard[k] == (k < 200 ? 0.f : 1.f + static_cast<float>(k - 200)));
};

// A latency that moved with no notification (a parameter, say) is caught by the
// adapter's latency check, which goes through the wrapper.
auto tBypassChecked = test("Plugin/theLatencyCheckWidensTheAddedBypassDelay") = []
{
    auto wrapper = makeWrapper<LatentEffect>();
    auto& plugin = pluginOf<LatentEffect>(wrapper);
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    plugin.latency = 150;
    check(!wrapper.takeLatencyChanged());

    auto host = LatentHost {};
    auto heard = std::vector<float>();

    for (auto b = 0; b < 4; ++b)
    {
        host.in[0] = ramp(1.f + static_cast<float>(b * blockSize));
        host.block(wrapper);
        heard.insert(heard.end(), host.out[0].begin(), host.out[0].end());
    }

    for (auto k = 0; k < static_cast<int>(heard.size()); ++k)
        check(heard[k] == (k < 150 ? 0.f : 1.f + static_cast<float>(k - 150)));
};

// A latency that follows the parameters, with its ceiling declared.
struct CappedLatentEffect : LatentEffect
{
    int maxLatencySamples() const noexcept override { return 180; }
};

// The delay is sized for the declared ceiling at prepare: a rise to it is heard
// whole with no latency check to widen the delay, so nothing is reallocated.
auto tBypassCeiling = test("Plugin/theAddedBypassDelayIsSizedForTheMaxLatency") = []
{
    auto wrapper = makeWrapper<CappedLatentEffect>();
    auto& plugin = pluginOf<CappedLatentEffect>(wrapper);
    plugin.latency = 2;
    setBypass(wrapper, true);
    wrapper.prepare(48000, blockSize);

    plugin.latency = 180;

    auto host = LatentHost {};
    auto heard = std::vector<float>();

    for (auto b = 0; b < 5; ++b)
    {
        host.in[0] = ramp(1.f + static_cast<float>(b * blockSize));
        host.block(wrapper);
        heard.insert(heard.end(), host.out[0].begin(), host.out[0].end());
    }

    for (auto k = 0; k < static_cast<int>(heard.size()); ++k)
        check(heard[k] == (k < 180 ? 0.f : 1.f + static_cast<float>(k - 180)));
};

// A port of a JUCE effect: its APVTS was "Legacy" with `cutoff` and `mode`, and
// it kept a `preset` property on the root.
struct LegacyParams : ParameterGroup
{
    LegacyParams() { add(cutoff, mode); }

    FloatParam cutoff {"Cutoff", 20.f, 20000.f, 1000.f, {.id = "cutoff"}};
    ChoiceParam mode {"Mode", {"Clean", "Warm", "Hot"}, 0, {.id = "mode"}};
};

struct LegacyOwnBypassParams : ParameterGroup
{
    LegacyOwnBypassParams() { add(cutoff, mode, bypass); }

    FloatParam cutoff {"Cutoff", 20.f, 20000.f, 1000.f, {.id = "cutoff"}};
    ChoiceParam mode {"Mode", {"Clean", "Warm", "Hot"}, 0, {.id = "mode"}};
    BoolParam bypass {"Bypass", false, {.id = "bypass", .bypass = true}};
};

std::atomic<int> legacyLoadsEver {0};

template <typename ParamsT>
struct LegacyEffectOf : StatePlugin<GainStateOf<ParamsT>>
{
    std::string_view name() const override { return "Legacy"; }
    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    bool loadLegacy(const ForeignState& foreign) override
    {
        ++legacyLoads;
        ++legacyLoadsEver;
        lastOrigin = foreign.origin;
        lastBypass = foreign.bypass;

        auto root = Compat::loadJuceApvtsBlob(
            foreign.bytes, this->params, {.rootType = "Legacy"});

        if (!root)
            return false;

        if (const auto* preset = root->property("preset"))
            this->state.preset = *preset;

        return true;
    }

    int legacyLoads = 0;
    ForeignOrigin lastOrigin = ForeignOrigin::JuceVST3;
    std::optional<bool> lastBypass;
};

using LegacyEffect = LegacyEffectOf<LegacyParams>;
using LegacyOwnBypassEffect = LegacyEffectOf<LegacyOwnBypassParams>;

struct NotificationCounter : HostEditListener
{
    void beginParameterEdit(int) noexcept override {}
    void performParameterEdit(int, float) noexcept override {}
    void endParameterEdit(int) noexcept override {}
    void parameterValuesChanged() noexcept override { ++values; }
    void stateChanged() noexcept override { ++states; }

    std::atomic<int> values {0};
    int states = 0;
};

// copyXmlToBinary's framing around a single-line XML.
std::string juceBlob(std::string_view xml)
{
    auto blob = std::string {"VC2!"};
    auto size = static_cast<uint32_t>(xml.size());

    for (auto i = 0; i < 4; ++i)
        blob += static_cast<char>((size >> (8 * i)) & 0xff);

    blob += xml;
    blob += '\0';
    return blob;
}

const auto legacyBlob =
    juceBlob("<Legacy preset=\"Old\"><PARAM id=\"cutoff\" value=\"440.0\"/>"
             "<PARAM id=\"mode\" value=\"2.0\"/></Legacy>");

ForeignState foreignState(std::string_view bytes,
                          std::optional<bool> bypass = std::nullopt,
                          StateContext context = StateContext::Session)
{
    auto state = ForeignState {};
    state.origin = ForeignOrigin::JuceAU;
    state.bytes = bytes;
    state.context = context;
    state.bypass = bypass;
    return state;
}

std::string legacyDocument(float cutoff, const std::string& preset)
{
    auto source = makeWrapper<LegacyEffect>();
    source.setParameter(0, cutoff);
    pluginOf<LegacyEffect>(source).state.preset = preset;
    pluginOf<LegacyEffect>(source).state.markChanged();
    return source.saveState(StateContext::Session);
}

auto tForeignDefault = test("Plugin/aPluginTakesNoForeignStateByDefault") = []
{
    auto wrapper = makeWrapper();
    check(!wrapper.loadForeignState(foreignState(legacyBlob, true)));
    check(!isBypassed(wrapper));

    auto plain = PluginWrapper(EA::makeOwned<ThrowingPlugin>());
    check(!plain.loadForeignState(foreignState(legacyBlob)));
};

auto tForeignInline = test("Plugin/aForeignStateLoadsAtOnceOnTheMessageThread") = []
{
    auto wrapper = makeWrapper<LegacyEffect>();
    auto& plugin = pluginOf<LegacyEffect>(wrapper);
    auto listener = NotificationCounter {};
    plugin.setHostEditListener(&listener);

    auto state = foreignState(legacyBlob, true);
    state.origin = ForeignOrigin::JuceAAX;
    check(wrapper.loadForeignState(state));

    check(plugin.legacyLoads == 1);
    check(plugin.lastOrigin == ForeignOrigin::JuceAAX);
    check(plugin.lastBypass == std::optional {true});
    check(near(plugin.params.cutoff.get(), 440.f));
    check(plugin.params.mode.getIndex() == 2);
    check(plugin.state.preset == "Old");
    check(isBypassed(wrapper));

    // Republished, and a load the host asked for: no dirty mark, and the
    // values are the adapter's to re-read on its own thread.
    check(plugin.isStateSnapshotCurrent());
    check(contains(wrapper.saveState(StateContext::Session), "Old"));
    check(listener.states == 0);
    check(listener.values == 0);

    plugin.setHostEditListener(nullptr);
};

auto tForeignRefused = test("Plugin/aRefusedForeignStateLeavesTheBypass") = []
{
    auto wrapper = makeWrapper<LegacyEffect>();
    auto& plugin = pluginOf<LegacyEffect>(wrapper);

    check(!wrapper.loadForeignState(foreignState("not a JUCE state", true)));
    check(plugin.legacyLoads == 1);
    check(!isBypassed(wrapper));

    auto otherRoot =
        juceBlob("<Other><PARAM id=\"cutoff\" value=\"440.0\"/></Other>");
    check(!wrapper.loadForeignState(foreignState(otherRoot, true)));
    check(near(plugin.params.cutoff.get(), 1000.f));
};

auto tForeignPreset = test("Plugin/aForeignPresetLeavesTheAddedBypass") = []
{
    auto wrapper = makeWrapper<LegacyEffect>();

    check(wrapper.loadForeignState(
        foreignState(legacyBlob, true, StateContext::Preset)));
    check(near(pluginOf<LegacyEffect>(wrapper).params.cutoff.get(), 440.f));
    check(!isBypassed(wrapper));

    // A state that carries no bypass leaves it where it was, as JUCE does.
    setBypass(wrapper, true);
    check(wrapper.loadForeignState(foreignState(legacyBlob)));
    check(isBypassed(wrapper));
};

auto tForeignOwnBypass =
    test("Plugin/aForeignBypassIsThePluginsWhenItHasItsOwn") = []
{
    auto wrapper = makeWrapper<LegacyOwnBypassEffect>();
    auto& plugin = pluginOf<LegacyOwnBypassEffect>(wrapper);
    check(!PluginWrapper::addsBypass(plugin, nativeIdentity));

    check(wrapper.loadForeignState(foreignState(legacyBlob, true)));
    check(plugin.lastBypass == std::optional {true});
    check(!plugin.params.bypass.isOn());
};

// A JUCE port's instrument: its saved trailer's bypass lands on the bypass the
// wrapper added, and a Session document then carries it.
struct LegacyInstrument : LegacyEffect
{
    BusLayout getBusLayout() const override { return BusLayout::instrument(); }
};

auto tForeignInstrumentBypass =
    test("Plugin/aJuceInstrumentsForeignBypassLandsOnTheAddedOne") = []
{
    auto wrapper = PluginWrapper(
        EA::makeOwned<LegacyInstrument>(), PluginFormat::VST3, juceIdentity);
    check(wrapper.plugin().parameters().entry(2).addedBypass);
    check(!isBypassed(wrapper));

    check(wrapper.loadForeignState(foreignState(legacyBlob, true)));
    check(isBypassed(wrapper));

    auto session = wrapper.saveState(StateContext::Session);
    check(contains(session, "__bypass"));

    auto reloaded = PluginWrapper(
        EA::makeOwned<LegacyInstrument>(), PluginFormat::VST3, juceIdentity);
    reloaded.loadState(session, StateContext::Session);
    check(isBypassed(reloaded));

    // Under MakeASound's scheme there is none for it to land on.
    auto native = makeWrapper<LegacyInstrument>();
    check(native.plugin().parameters().bypassIndex() < 0);
    check(native.loadForeignState(foreignState(legacyBlob, true)));
};

auto tForeignDeferred = test("Plugin/aForeignStateFromAnotherThreadLoadsLater") = []
{
    auto wrapper = makeWrapper<LegacyEffect>();
    auto& plugin = pluginOf<LegacyEffect>(wrapper);
    auto listener = NotificationCounter {};
    plugin.setHostEditListener(&listener);

    auto taken = false;

    {
        // The bytes go before the load runs: the wrapper keeps its own copy.
        auto bytes = std::string {legacyBlob};
        auto host = eacp::Threads::Thread(
            [&] { taken = wrapper.loadForeignState(foreignState(bytes, true)); });
        host.join();
    }

    check(taken);
    check(plugin.legacyLoads == 0);
    check(near(plugin.params.cutoff.get(), 1000.f));

    check(pumpUntil([&] { return plugin.legacyLoads == 1; }));
    check(near(plugin.params.cutoff.get(), 440.f));
    check(plugin.state.preset == "Old");
    check(isBypassed(wrapper));
    check(listener.values == 1);
    check(listener.states == 0);

    plugin.setHostEditListener(nullptr);
};

auto tForeignThenNative =
    test("Plugin/aLaterNativeLoadDropsAQueuedForeignState") = []
{
    auto document = legacyDocument(100.f, "Native");
    auto wrapper = makeWrapper<LegacyEffect>();
    auto& plugin = pluginOf<LegacyEffect>(wrapper);

    auto host = eacp::Threads::Thread(
        [&] { wrapper.loadForeignState(foreignState(legacyBlob)); });
    host.join();

    wrapper.loadState(document, StateContext::Session);
    eacp::Threads::runEventLoopFor(eacp::Time::MS {100});

    check(plugin.legacyLoads == 0);
    check(near(plugin.params.cutoff.get(), 100.f));
    check(plugin.state.preset == "Native");
};

auto tNativeThenForeign = test("Plugin/aForeignStateDropsAQueuedNativeLoad") = []
{
    auto document = legacyDocument(100.f, "Native");
    auto wrapper = makeWrapper<LegacyEffect>();
    auto& plugin = pluginOf<LegacyEffect>(wrapper);

    auto host = eacp::Threads::Thread(
        [&] { wrapper.loadState(document, StateContext::Session); });
    host.join();
    check(near(plugin.params.cutoff.get(), 100.f));

    check(wrapper.loadForeignState(foreignState(legacyBlob)));
    eacp::Threads::runEventLoopFor(eacp::Time::MS {100});

    check(near(plugin.params.cutoff.get(), 440.f));
    check(plugin.state.preset == "Old");
};

auto tForeignTwice = test("Plugin/onlyTheLatestQueuedForeignStateRuns") = []
{
    const auto second = juceBlob(
        "<Legacy preset=\"Second\"><PARAM id=\"cutoff\" value=\"220\"/></Legacy>");
    auto wrapper = makeWrapper<LegacyEffect>();
    auto& plugin = pluginOf<LegacyEffect>(wrapper);

    for (const auto* bytes: {&legacyBlob, &second})
    {
        auto host = eacp::Threads::Thread(
            [&] { wrapper.loadForeignState(foreignState(*bytes)); });
        host.join();
    }

    check(pumpUntil([&] { return plugin.state.preset == "Second"; }));
    eacp::Threads::runEventLoopFor(eacp::Time::MS {50});

    check(plugin.legacyLoads == 1);
    check(near(plugin.params.cutoff.get(), 220.f));
};

auto tForeignTeardown = test("Plugin/aForeignStateQueuedPastTeardownDrops") = []
{
    legacyLoadsEver = 0;

    {
        auto wrapper = makeWrapper<LegacyEffect>();
        auto host = eacp::Threads::Thread(
            [&] { wrapper.loadForeignState(foreignState(legacyBlob)); });
        host.join();
    }

    eacp::Threads::runEventLoopFor(eacp::Time::MS {100});
    check(legacyLoadsEver == 0);
};

// A plugin whose parameter is renamed at run time, as a hosted plugin's is.
struct RenamingPlugin : Plugin
{
    struct Param : FloatParam
    {
        using FloatParam::FloatParam;
        using FloatParam::setDisplayInfo;
    };

    struct Params : ParameterGroup
    {
        Params() { add(level); }
        Param level {"Level", 0.f, 1.f, 0.5f};
    };

    RenamingPlugin() { setParameters(ParameterList {params}); }

    std::string_view name() const override { return "Renaming"; }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    void rename(std::string_view to)
    {
        params.level.setDisplayInfo(to, {}, {});
        refreshParameterNames();
    }

    Params params;
};

struct InfoCounter : HostEditListener
{
    void beginParameterEdit(int) noexcept override {}
    void performParameterEdit(int, float) noexcept override {}
    void endParameterEdit(int) noexcept override {}
    void parameterInfoChanged() noexcept override { ++infos; }

    int infos = 0;
};

auto tRenameNotifies = test("Plugin/aRenameTellsTheHostOnlyWhenANameChanged") = []
{
    auto plugin = RenamingPlugin {};
    auto listener = InfoCounter {};
    plugin.setHostEditListener(&listener);

    plugin.rename("Volume");
    check(plugin.parameters().entry(0).displayName == "Volume");
    check(listener.infos == 1);

    plugin.rename("Volume");
    check(listener.infos == 1);

    plugin.setHostEditListener(nullptr);
};

// A plugin that re-stages after a load and captures before a save, each a
// markChanged() of its own, as one hosting another plugin does.
struct RestagingState : GainStateOf<GainParams>
{
    void reflect(Miro::Reflector& ref) override
    {
        GainStateOf::reflect(ref);
        ref["staged"](staged);
        ref["captured"](captured);
    }

    std::string staged;
    std::string captured;
};

struct RestagingPlugin : StatePlugin<RestagingState>
{
    std::string_view name() const override { return "Restaging"; }
    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }
    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    void loadState(std::string_view data, StateContext context) override
    {
        StatePlugin::loadState(data, context);
        restage();
    }

    // Every load, the host's included, through the one loadState above.
    void loadStateExceptParameters(std::string_view data,
                                   StateContext context) override
    {
        loadState(data, context);
    }

    std::string saveState(StateContext context) override
    {
        state.captured = "Capture " + std::to_string(++captures);
        state.markChanged();
        return StatePlugin::saveState(context);
    }

    void restage()
    {
        state.staged = "Staged " + state.preset;
        state.markChanged();
        state.staged += " twice";
        state.markChanged();
    }

    template <typename Fn>
    void quietly(Fn&& fn)
    {
        auto quiet = quietStateChanges();
        fn();
    }

    int captures = 0;
};

bool documentsHold(const RestagingPlugin& plugin, const std::string& part)
{
    for (auto context: {StateContext::Preset, StateContext::Session})
        if (!contains(plugin.state.publishedDocument(context), part))
            return false;

    return true;
}

std::string restagingDocument(const std::string& preset)
{
    auto source = RestagingPlugin {};
    source.state.preset = preset;
    return source.state.serialize(StateContext::Session);
}

auto tQuietLoad = test("Plugin/aLoadAndItsRestagingNeverDirtyTheHost") = []
{
    auto wrapper = makeWrapper<RestagingPlugin>();
    auto& plugin = pluginOf<RestagingPlugin>(wrapper);
    auto listener = NotificationCounter {};
    plugin.setHostEditListener(&listener);

    wrapper.loadState(restagingDocument("Pad"), StateContext::Session);

    check(listener.states == 0);
    check(plugin.isStateSnapshotCurrent());
    check(documentsHold(plugin, R"("staged":"Staged Pad twice")"));

    // A load from the host's own thread, whose rest runs here later.
    auto document = restagingDocument("Lead");
    auto host = eacp::Threads::Thread(
        [&] { wrapper.loadState(document, StateContext::Session); });
    host.join();

    check(pumpUntil([&] { return plugin.state.preset == "Lead"; }));
    check(listener.states == 0);
    check(plugin.isStateSnapshotCurrent());
    check(documentsHold(plugin, R"("staged":"Staged Lead twice")"));

    plugin.setHostEditListener(nullptr);
};

auto tQuietSave = test("Plugin/aSaveThatCapturesStateNeverDirtiesTheHost") = []
{
    auto wrapper = makeWrapper<RestagingPlugin>();
    auto& plugin = pluginOf<RestagingPlugin>(wrapper);
    auto listener = NotificationCounter {};
    plugin.setHostEditListener(&listener);

    auto session = wrapper.saveState(StateContext::Session);
    check(contains(session, R"("captured":"Capture 1")"));

    auto preset = wrapper.saveState(StateContext::Preset);
    check(contains(preset, R"("captured":"Capture 2")"));

    check(listener.states == 0);
    check(plugin.isStateSnapshotCurrent());
    check(documentsHold(plugin, R"("captured":"Capture 2")"));

    // Off the message thread the host reads the snapshot, which holds it too.
    auto offThread = std::string();
    auto host = eacp::Threads::Thread(
        [&] { offThread = wrapper.saveState(StateContext::Session); });
    host.join();
    check(contains(offThread, R"("captured":"Capture 2")"));

    plugin.setHostEditListener(nullptr);
};

auto tGenuineEdit = test("Plugin/anEditOutsideALoadOrSaveDirtiesTheHostOnce") = []
{
    auto wrapper = makeWrapper<RestagingPlugin>();
    auto& plugin = pluginOf<RestagingPlugin>(wrapper);
    auto listener = NotificationCounter {};
    plugin.setHostEditListener(&listener);

    wrapper.loadState(restagingDocument("Pad"), StateContext::Session);
    wrapper.saveState(StateContext::Session);
    check(listener.states == 0);

    plugin.state.preset = "Edited";
    plugin.state.markChanged();

    check(listener.states == 1);
    check(plugin.isStateSnapshotCurrent());
    check(documentsHold(plugin, R"("preset":"Edited")"));

    plugin.setHostEditListener(nullptr);
};

// Under the scope the snapshot waits for the outermost one to close, then
// publishes once with everything marked inside it.
auto tQuietScope = test("Plugin/quietStateChangesPublishOnceWhenTheyClose") = []
{
    auto plugin = RestagingPlugin {};
    auto listener = NotificationCounter {};
    plugin.setHostEditListener(&listener);

    plugin.quietly(
        [&]
        {
            plugin.quietly(
                [&]
                {
                    plugin.state.preset = "Inner";
                    plugin.restage();
                });

            check(!plugin.isStateSnapshotCurrent());

            plugin.state.preset = "Outer";
            plugin.state.markChanged();
            plugin.notifyHostStateChanged();
        });

    check(listener.states == 0);
    check(plugin.isStateSnapshotCurrent());
    check(documentsHold(plugin, R"("preset":"Outer")"));
    check(documentsHold(plugin, R"("staged":"Staged Inner twice")"));

    plugin.setHostEditListener(nullptr);
};
} // namespace
} // namespace PluginTests
