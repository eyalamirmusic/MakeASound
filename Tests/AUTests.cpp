// The AU adapter hosted in-process through AudioToolbox's C API: component
// types, the factory, channel negotiation, a whole render, parameters and their
// text, the edit gate and gesture events, state through ClassInfo, MIDI in and
// out, Reset, latency and the Cocoa view.

#include "AUTestHost.h"
#include "JuceFixtures.h"
#include "TamberPlugFixtures.h"

#include <MakeASound/Plugin/AU/CocoaUI.h>
#include <MakeASound/Plugin/AU/HostParameters.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/ThreadUtils.h>

#include <objc/runtime.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>

namespace AUTests
{
using namespace nano;
using namespace TestPlugins;
using namespace AUHost;

namespace
{
using Module::ScopedStandIn;

struct LatencyParams : ParameterGroup
{
    LatencyParams() { add(latency); }

    FloatParam latency {"Latency", 0.f, 1000.f, 0.f, {.versionHint = 1}};
};

// latencySamples() is a parameter's value.
struct LatencyPlugin : StatePlugin<State<LatencyParams>>
{
    std::string_view name() const override { return "Latency"; }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    int latencySamples() const noexcept override
    {
        return static_cast<int>(std::lround(params.latency.getValue()));
    }

    int tailSamples() const noexcept override { return tail; }

    void announceLatency() { notifyHostLatencyChanged(); }

    int tail = 0;
};

// One parameter per curve an AU host can be told of, and the steps it can take.
struct CurveParams : ParameterGroup
{
    CurveParams()
    {
        add(squareRoot, squared, cubed, cubeRoot, symmetric, skewed);
        add(steppedFloat, wholeFloat, count);
    }

    static constexpr auto hint = ParameterOptions {.versionHint = 1};

    FloatParam squareRoot {"Square root", {10.f, 110.f, 0.f, 0.5f}, 20.f, hint};
    FloatParam squared {"Squared", {-5.f, 5.f, 0.f, 2.f}, 0.f, hint};
    FloatParam cubed {"Cubed", {0.f, 8.f, 0.f, 3.f}, 1.f, hint};
    FloatParam cubeRoot {"Cube root", {0.f, 1.f, 0.f, 1.f / 3.f}, 0.1f, hint};
    FloatParam symmetric {"Symmetric", {-1.f, 1.f, 0.f, 0.5f, true}, 0.f, hint};
    FloatParam skewed {"Skewed", {0.f, 100.f, 0.f, 0.3f}, 10.f, hint};
    FloatParam steppedFloat {"Stepped float", {0.f, 1.f, 0.25f}, 0.5f, hint};
    FloatParam wholeFloat {"Whole float", {2.f, 10.f, 1.f}, 4.f, hint};
    IntParam count {"Count", 1, 8, 2, hint};

    // The gain plugin's DSP reads this.
    DecibelParam gain {"Gain", -60.f, 12.f, 0.f, hint};
};

using CurvePlugin = GainPluginOf<CurveParams>;

// Sounds 1 while any note is held; reset() lets go of every one.
struct HoldingSynth : Plugin
{
    std::string_view name() const override { return "Holding"; }

    BusLayout getBusLayout() const override { return BusLayout::instrument(); }

    void prepare(const ProcessSpec&) override {}

    void reset() noexcept override
    {
        held = 0;
        ++resets;
    }

    void process(ProcessContext& context) noexcept override
    {
        for (const auto& event: context.mainMidiIn())
        {
            if (event.isNoteOn())
                ++held;
            else if (event.isNoteOff())
                held = std::max(0, held - 1);
        }

        context.mainOutput().fill(held > 0 ? 1.f : 0.f);
    }

    int held = 0;
    int resets = 0;
};

// Two stereo outputs: bus 0 reads 0.25 and bus 1 0.75.
struct TwoOutputSynth : Plugin
{
    std::string_view name() const override { return "TwoOutputs"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::instrument();
        layout.outputs.add({"Aux", 2, false});
        return layout;
    }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        ++processed;
        context.outputs[0].fill(0.25f);
        context.outputs[1].fill(0.75f);
    }

    int processed = 0;
};

// Buses with names of their own, one of them empty and one with no channels.
struct NamedBusEffect : Plugin
{
    std::string_view name() const override { return "NamedBuses"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout {};
        layout.inputs.add({"Main In", 2});
        layout.inputs.add({"Sidechain", 2, false});
        layout.outputs.add({"Main Out", 2});
        layout.outputs.add({"", 2, false});
        layout.outputs.add({"Disabled", 0, false});
        return layout;
    }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}
};

// A stereo sidechain, off by default, beside a main pair of one or two channels;
// it takes the sidechain at either width where takes() says so.
struct SidechainEffect : Plugin
{
    std::string_view name() const override { return "Sidechain"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout {};
        layout.inputs.add({"Input", 2});
        layout.inputs.add({.name = "Sidechain",
                           .numChannels = 2,
                           .isMain = false,
                           .activeByDefault = false});
        layout.outputs.add({"Output", 2});
        return layout;
    }

    bool acceptsLayout(const BusLayout& proposed) const override
    {
        if (proposed.inputs.size() != 2 || proposed.outputs.size() != 1
            || !proposed.midiInputs.empty() || !proposed.midiOutputs.empty())
            return false;

        auto main = proposed.getMainInputChannels();
        auto sidechain = proposed.inputs[1].numChannels;

        return main == proposed.getMainOutputChannels() && main >= 1 && main <= 2
               && sidechain >= 1 && sidechain <= 2 && takes(main, sidechain);
    }

    virtual bool takes(int, int) const noexcept { return true; }

    void prepare(const ProcessSpec& specToUse) override
    {
        spec = specToUse;
        ++prepares;
    }

    void process(ProcessContext& context) noexcept override
    {
        ++processed;
        sidechainChannels =
            context.inputs.size() > 1 ? context.inputs[1].getNumChannels() : -1;
    }

    ProcessSpec spec;
    int prepares = 0;
    int processed = 0;
    int sidechainChannels = -1;
};

// A mono sidechain only beside a mono main pair.
struct MonoPairedSidechainEffect : SidechainEffect
{
    bool takes(int main, int sidechain) const noexcept override
    {
        return sidechain == 2 || main == 1;
    }
};

// The default acceptsLayout: the declared layout and nothing else.
struct ExactSidechainEffect : SidechainEffect
{
    bool acceptsLayout(const BusLayout& proposed) const override
    {
        return Plugin::acceptsLayout(proposed);
    }
};

// Records every controller value it is handed, in order.
struct CountingSynth : Plugin
{
    std::string_view name() const override { return "Counting"; }

    BusLayout getBusLayout() const override { return BusLayout::instrument(); }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        for (const auto& event: context.mainMidiIn())
            if (const auto* cc = event.asControlChange();
                cc != nullptr && numValues < values.size())
                values[numValues++] = static_cast<int>(std::lround(cc->value * 127));
    }

    std::array<int, 256> values {};
    int numValues = 0;
};

// A host transport at a fixed timeline position, cycling over beats 4 to 8.
// state is the v1 callback, state2 the v2 one, which also says `recording`.
struct Transport
{
    static OSStatus state(void* userData,
                          Boolean* isPlaying,
                          Boolean* changed,
                          Float64* sampleInTimeline,
                          Boolean* isCycling,
                          Float64* cycleStart,
                          Float64* cycleEnd)
    {
        const auto& transport = *static_cast<const Transport*>(userData);
        *isPlaying = true;
        *changed = false;
        *sampleInTimeline = transport.sampleInTimeline;
        *isCycling = true;
        *cycleStart = 4.0;
        *cycleEnd = 8.0;
        return noErr;
    }

    static OSStatus state2(void* userData,
                           Boolean* isPlaying,
                           Boolean* isRecording,
                           Boolean* changed,
                           Float64* sampleInTimeline,
                           Boolean* isCycling,
                           Float64* cycleStart,
                           Float64* cycleEnd)
    {
        *isRecording = static_cast<const Transport*>(userData)->recording;
        return state(userData,
                     isPlaying,
                     changed,
                     sampleInTimeline,
                     isCycling,
                     cycleStart,
                     cycleEnd);
    }

    Float64 sampleInTimeline = 0.0;
    bool recording = false;
};

void setHostCallbacks(AudioUnit unit, const HostCallbackInfo& callbacks)
{
    check(AudioUnitSetProperty(unit,
                               kAudioUnitProperty_HostCallbacks,
                               kAudioUnitScope_Global,
                               0,
                               &callbacks,
                               sizeof(callbacks))
          == noErr);
}

bool near(double a, double b, double tolerance = 1e-4)
{
    return std::abs(a - b) < tolerance;
}

template <typename Predicate>
bool pumpUntil(Predicate ready)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {5000});
}

std::string toUtf8(CFStringRef text)
{
    if (text == nullptr)
        return {};

    auto buffer = std::array<char, 256> {};
    CFStringGetCString(text, buffer.data(), buffer.size(), kCFStringEncodingUTF8);
    return buffer.data();
}

// Owns a +1 Core Foundation reference.
template <typename T>
struct CFOwned
{
    explicit CFOwned(T ref = nullptr)
        : value(ref)
    {
    }

    ~CFOwned()
    {
        if (value != nullptr)
            CFRelease(value);
    }

    CFOwned(const CFOwned&) = delete;
    CFOwned& operator=(const CFOwned&) = delete;

    T value;
};

template <typename P>
CFPropertyListRef copyClassInfo(UnitHost<P>& host)
{
    auto info = CFPropertyListRef {};
    auto size = UInt32 {sizeof(info)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_ClassInfo,
                               kAudioUnitScope_Global,
                               0,
                               &info,
                               &size)
          == noErr);
    return info;
}

template <typename P>
OSStatus restoreClassInfo(UnitHost<P>& host, CFPropertyListRef info)
{
    return AudioUnitSetProperty(host.unit,
                                kAudioUnitProperty_ClassInfo,
                                kAudioUnitScope_Global,
                                0,
                                &info,
                                sizeof(info));
}

void moveEveryParameter(GainParams& params)
{
    params.gain.setValue(-12.f);
    params.filter.cutoff.setValue(440.f);
    params.mode.setValue(2.f);
    params.bypass.setValue(1.f);
    params.width.setValue(0.9f);
}

void fillRamp(HostBus& bus)
{
    for (auto ch = 0; ch < bus.numChannels(); ++ch)
        for (auto s = 0; s < maxBlock; ++s)
            bus.storage[ch][s] = 0.01f * static_cast<float>(s + ch);
}

auto tComponentType = test("AU/componentTypesFollowTheCategory") = []
{
    auto module = describeModule();
    auto plugin = module.plugins[0];

    using Kind = MakeASound::Category;

    auto typeOf = [&](Kind category, PluginCreateFn create)
    {
        plugin.category = category;
        plugin.create = std::move(create);
        return AU::componentInfoFor(module, plugin).type;
    };

    auto effect = [] { return OwningPointer<Plugin>(EA::makeOwned<GainPlugin>()); };
    auto withMidiIn = []
    { return OwningPointer<Plugin>(EA::makeOwned<SynthPlugin>()); };

    check(typeOf(Kind::Effect, effect) == kAudioUnitType_Effect);
    check(typeOf(Kind::Effect, withMidiIn) == kAudioUnitType_MusicEffect);
    check(typeOf(Kind::Instrument, withMidiIn) == kAudioUnitType_MusicDevice);
    check(typeOf(Kind::MidiEffect, withMidiIn) == kAudioUnitType_MIDIProcessor);

    auto gain = AU::componentInfoFor(module, module.plugins[0]);
    check(gain.subtype == FourCC("Gain").toUint32());
    check(gain.manufacturer == FourCC("MaSo").toUint32());
    check(gain.numInputBuses == 1 && gain.numOutputBuses == 1);

    auto echo = AU::componentInfoFor(module, module.plugins[1]);
    check(echo.type == kAudioUnitType_MusicDevice);
    check(echo.numInputBuses == 0 && echo.numOutputBuses == 1);

    check(FourCC::fromUint32(kAudioUnitType_MusicDevice) == FourCC("aumu"));
    check(AU::findPlugin(module, FourCC("Echo").toUint32()) == &module.plugins[1]);
    check(AU::findPlugin(module, FourCC("Nope").toUint32()) == nullptr);
    check(AU::versionNumber("1.2.3") == 0x010203);
    check(AU::versionNumber("2") == 0x020000);
};

auto tFactory = test("AU/theFactoryInstantiatesEveryPluginOfTheModule") = []
{
    for (auto code: {FourCC("Gain"), FourCC("Echo")})
    {
        auto expected = descriptionFor(code);
        auto unit = AudioComponentInstance {};
        check(AudioComponentInstanceNew(componentFor(code), &unit) == noErr);

        auto actual = AudioComponentDescription {};
        check(AudioComponentGetDescription(AudioComponentInstanceGetComponent(unit),
                                           &actual)
              == noErr);
        check(actual.componentType == expected.componentType);
        check(actual.componentSubType == code.toUint32());
        check(actual.componentManufacturer == FourCC("MaSo").toUint32());

        check(Module::lastCreated != nullptr);
        check(Module::lastCreated->format() == PluginFormat::AU);
        check(Module::lastCreated->name()
              == (code == FourCC("Gain") ? "Gain" : "Synth"));

        AudioComponentInstanceDispose(unit);
    }
};

auto tFactoryRefuses = test("AU/theFactoryRefusesCodesItDoesNotShip") = []
{
    auto unknown = descriptionFor("Gain");
    unknown.componentSubType = FourCC("Nope").toUint32();

    auto otherMaker = descriptionFor("Gain");
    otherMaker.componentManufacturer = FourCC("Othr").toUint32();

    auto wrongType = descriptionFor("Gain");
    wrongType.componentType = kAudioUnitType_Output;

    for (const auto& desc: {unknown, otherMaker, wrongType})
    {
        check(MakeASoundAUFactory(&desc) == nullptr);

        auto unit = AudioComponentInstance {};
        check(AudioComponentInstanceNew(registerComponent(desc), &unit) != noErr);
        check(unit == nullptr);
    }

    check(MakeASoundAUFactory(nullptr) == nullptr);
};

auto tSupportedChannels = test("AU/supportedChannelsAreWhatThePluginAccepts") = []
{
    auto supported = [](AudioComponentInstance unit)
    {
        auto size = UInt32 {};
        auto writable = Boolean {};
        check(AudioUnitGetPropertyInfo(unit,
                                       kAudioUnitProperty_SupportedNumChannels,
                                       kAudioUnitScope_Global,
                                       0,
                                       &size,
                                       &writable)
              == noErr);

        auto infos = std::vector<AUChannelInfo>(size / sizeof(AUChannelInfo));
        AudioUnitGetProperty(unit,
                             kAudioUnitProperty_SupportedNumChannels,
                             kAudioUnitScope_Global,
                             0,
                             infos.data(),
                             &size);

        auto pairs = std::vector<std::pair<int, int>> {};

        for (const auto& info: infos)
            pairs.emplace_back(info.inChannels, info.outChannels);

        return pairs;
    };

    auto gain = UnitHost<GainPlugin>("Gain", Start::Open);
    check(supported(gain.unit) == std::vector<std::pair<int, int>> {{1, 1}, {2, 2}});

    auto echo = UnitHost<SynthPlugin>("Echo", Start::Open);
    check(supported(echo.unit) == std::vector<std::pair<int, int>> {{0, 2}});

    for (auto scope: {kAudioUnitScope_Input, kAudioUnitScope_Output})
    {
        auto format = gain.format(scope, 0);
        check(format.mChannelsPerFrame == 2);
        check(format.mFormatID == kAudioFormatLinearPCM);
        check((format.mFormatFlags & kAudioFormatFlagIsFloat) != 0);
        check((format.mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0);
    }
};

auto tMono = test("AU/monoIsReachedOneElementAtATime") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    check(host.setChannels(kAudioUnitScope_Input, 0, 1) == noErr);
    check(host.setChannels(kAudioUnitScope_Output, 0, 1) == noErr);
    check(host.initialize() == noErr);

    const auto& layout = host.plugin().spec.layout;
    check(layout.getMainInputChannels() == 1);
    check(layout.getMainOutputChannels() == 1);

    fillRamp(host.inputs[0]);
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][10] == host.inputs[0].storage[0][10]);

    check(host.setChannels(kAudioUnitScope_Input, 0, 2) != noErr);
};

auto tRefusedPair = test("AU/aRefusedPairFailsInitialize") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    check(host.setChannels(kAudioUnitScope_Input, 0, 3) != noErr);
    check(host.setChannels(kAudioUnitScope_Input, 0, 1) == noErr);
    check(host.initialize() != noErr);
    check(host.plugin().spec.sampleRate == 0);

    check(host.setChannels(kAudioUnitScope_Output, 0, 1) == noErr);
    check(host.initialize() == noErr);

    auto echo = UnitHost<SynthPlugin>("Echo", Start::Open);
    check(echo.setChannels(kAudioUnitScope_Output, 0, 1) != noErr);
};

// Sets the main pair and the sidechain, in either order, then initializes.
template <typename P>
OSStatus negotiate(UnitHost<P>& host, int main, int sidechain, bool sidechainFirst)
{
    auto setSidechain = [&]
    { return host.setChannels(kAudioUnitScope_Input, 1, sidechain); };

    auto sidechainStatus = sidechainFirst ? setSidechain() : noErr;
    check(host.setChannels(kAudioUnitScope_Input, 0, main) == noErr);
    check(host.setChannels(kAudioUnitScope_Output, 0, main) == noErr);

    if (!sidechainFirst)
        sidechainStatus = setSidechain();

    check(sidechainStatus == noErr);
    return host.initialize();
}

auto tMonoSidechain = test("AU/aSidechainTakesAWidthThePluginAccepts") = []
{
    auto standIn = ScopedStandIn<SidechainEffect>(Module::gainStandIn);

    for (auto main: {1, 2})
    {
        for (auto sidechainFirst: {false, true})
        {
            auto host = UnitHost<SidechainEffect>("Gain", Start::Open);
            check(negotiate(host, main, 1, sidechainFirst) == noErr);

            auto& plugin = host.plugin();
            check(plugin.prepares == 1);
            check(plugin.spec.layout.getMainInputChannels() == main);
            check(plugin.spec.layout.getMainOutputChannels() == main);
            check(plugin.spec.layout.inputs.size() == 2);

            if (plugin.spec.layout.inputs.size() == 2)
                check(plugin.spec.layout.inputs[1].numChannels == 1);

            check(host.inputs.size() == 2 && host.inputs[1].numChannels() == 1);
            check(host.render(maxBlock) == noErr);
            check(plugin.processed == 1);
            check(plugin.sidechainChannels == 1);
        }
    }
};

auto tPairedSidechain = test("AU/initializeJudgesTheSidechainWithTheMainPair") = []
{
    auto standIn = ScopedStandIn<MonoPairedSidechainEffect>(Module::gainStandIn);

    {
        auto host = UnitHost<MonoPairedSidechainEffect>("Gain", Start::Open);
        std::ignore = host.setChannels(kAudioUnitScope_Input, 1, 1);
        check(host.initialize() != noErr);
        check(host.plugin().prepares == 0);
    }

    for (auto sidechainFirst: {false, true})
    {
        auto host = UnitHost<MonoPairedSidechainEffect>("Gain", Start::Open);
        check(negotiate(host, 1, 1, sidechainFirst) == noErr);

        const auto& layout = host.plugin().spec.layout;
        check(layout.getMainInputChannels() == 1);
        check(layout.inputs.size() == 2 && layout.inputs[1].numChannels == 1);
    }
};

auto tExactSidechain = test("AU/aSidechainKeepsItsDeclaredWidthByDefault") = []
{
    auto standIn = ScopedStandIn<ExactSidechainEffect>(Module::gainStandIn);
    auto host = UnitHost<ExactSidechainEffect>("Gain", Start::Open);

    check(host.setChannels(kAudioUnitScope_Input, 1, 1) != noErr);
    check(host.setChannels(kAudioUnitScope_Input, 1, 3) != noErr);
    check(host.setChannels(kAudioUnitScope_Input, 1, 2) == noErr);
    check(host.initialize() == noErr);
    check(host.plugin().spec.layout == host.plugin().getBusLayout());
};

auto tPrepare = test("AU/initializePreparesThePlugin") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();

    check(plugin.spec.sampleRate == 48000);
    check(plugin.spec.maxBlockSize == maxBlock);
    check(plugin.spec.layout == BusLayout::stereoInOut());
    check(plugin.formatAtConstruction == PluginFormat::Unknown);
    check(plugin.formatAtPrepare == PluginFormat::AU);
    check(plugin.resets == 1);

    check(host.initialize(44100.0, 32) == noErr);
    check(plugin.spec.sampleRate == 44100);
    check(plugin.spec.maxBlockSize == 32);
};

auto tFractionalRate = test("AU/aFractionalRateReachesThePluginUnrounded") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();

    check(host.initialize(44055.94, maxBlock) == noErr);
    check(plugin.spec.sampleRate == 44055.94);
    check(plugin.spec.roundedSampleRate() == 44056);

    check(host.initialize(48047.5, maxBlock) == noErr);
    check(plugin.spec.sampleRate == 48047.5);
};

auto tUnity = test("AU/aBlockAtUnityPassesTheInput") = []
{
    for (auto inPlace: {false, true})
    {
        auto host = UnitHost<GainPlugin>("Gain");
        host.inPlace = inPlace;
        fillRamp(host.inputs[0]);
        host.outputs[0].fill(-1.f);

        auto expected = host.inputs[0].storage;

        check(host.render(maxBlock) == noErr);
        check(host.pulls == 1);
        check(host.plugin().processed == 1);

        for (auto ch = 0; ch < 2; ++ch)
            for (auto s = 0; s < maxBlock; ++s)
                check(host.outputs[0].storage[ch][s] == expected[ch][s]);

        check(host.plugin().seenInput[1][5] == expected[1][5]);
        check(host.plugin().boundSamples == 4 * maxBlock);
    }
};

auto tUnitBuffers = test("AU/aBlockIntoTheUnitsOwnBuffers") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    fillRamp(host.inputs[0]);

    check(host.render(maxBlock, false) == noErr);
    check(host.rendered->mBuffers[0].mData != nullptr);
    check(host.rendered->mBuffers[0].mData != host.outputs[0].storage[0].data());

    for (auto s = 0; s < maxBlock; ++s)
        check(host.renderedSample(1, s) == host.inputs[0].storage[1][s]);
};

auto tGainApplies = test("AU/aHostWriteLandsInTheNextBlock") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    fillRamp(host.inputs[0]);

    check(host.hostWrites(host.hostIdOf(gain), -6.f) == noErr);
    check(near(host.hostValue(host.hostIdOf(gain)), -6.f));

    check(host.render(maxBlock) == noErr);
    check(near(gain.getValue(), -6.f));

    auto factor = gain.gain();
    check(near(host.outputs[0].storage[0][20],
               host.inputs[0].storage[0][20] * factor));
};

auto tUnconnected = test("AU/anUnconnectedInputRendersSilence") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);
    host.connectInputs = false;
    check(host.initialize() == noErr);

    host.outputs[0].fill(1.f);
    check(host.render(maxBlock) == noErr);
    check(host.plugin().processed == 1);

    for (const auto& channel: host.outputs[0].storage)
        for (auto s = 0; s < maxBlock; ++s)
            check(channel[s] == 0.f);
};

// A render callback that answers with no memory at all: every mData null.
OSStatus pullNullBuffers(void*,
                         AudioUnitRenderActionFlags*,
                         const AudioTimeStamp*,
                         UInt32,
                         UInt32,
                         AudioBufferList* ioData)
{
    for (auto ch = UInt32 {0}; ch < ioData->mNumberBuffers; ++ch)
        ioData->mBuffers[ch].mData = nullptr;

    return noErr;
}

void feedNullBuffers(AudioUnit unit, UInt32 element)
{
    auto callback = AURenderCallbackStruct {&pullNullBuffers, nullptr};
    check(AudioUnitSetProperty(unit,
                               kAudioUnitProperty_SetRenderCallback,
                               kAudioUnitScope_Input,
                               element,
                               &callback,
                               sizeof(callback))
          == noErr);
}

auto tNullInput = test("AU/anInputPulledAsNullBuffersIsSilence") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    feedNullBuffers(host.unit, 0);
    host.outputs[0].fill(1.f);

    check(host.render(maxBlock) == noErr);
    check(host.plugin().processed == 1);
    check(host.plugin().boundSamples == 4 * maxBlock);

    for (const auto& channel: host.outputs[0].storage)
        for (auto s = 0; s < maxBlock; ++s)
            check(channel[s] == 0.f);
};

// One null mData beside real memory: the plugin writes scratch for it and the
// real channel is processed. (The SDK then refuses to copy into a null buffer, so
// the render's status is its own.)
auto tNullOutputChannel = test("AU/aNullOutputChannelIsScratchBesideRealOnes") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    fillRamp(host.inputs[0]);
    host.outputs[0].fill(-1.f);

    auto& list = host.outputs[0].list(maxBlock);
    list.mBuffers[1].mData = nullptr;

    auto flags = AudioUnitRenderActionFlags {};
    auto timestamp = AudioTimeStamp {};
    timestamp.mFlags = kAudioTimeStampSampleTimeValid;
    std::ignore = AudioUnitRender(host.unit, &flags, &timestamp, 0, maxBlock, &list);

    check(host.plugin().processed == 1);
    check(host.plugin().boundSamples == 4 * maxBlock);
    for (auto s = 0; s < maxBlock; ++s)
        check(host.outputs[0].storage[0][s] == host.inputs[0].storage[0][s]);

    check(std::all_of(host.outputs[0].storage[1].begin(),
                      host.outputs[0].storage[1].end(),
                      [](auto s) { return s == -1.f; }));
};

// MINDst-Drums' shape: an aux output the host does not allocate (and so has no
// buffers while bus 0 renders) and a sidechain pulled as null buffers. The
// plugin sees every bus at its declared width, the main and the active aux are
// right.
auto tAbsentBuses = test("AU/inactiveBusesReachThePluginAsSilentScratch") = []
{
    auto host =
        UnitHost<AbsentChannelsPlugin>(absentChannelsComponent(), Start::Open);
    auto noAllocation = UInt32 {0};
    check(AudioUnitSetProperty(host.unit,
                               kAudioUnitProperty_ShouldAllocateBuffer,
                               kAudioUnitScope_Output,
                               1,
                               &noAllocation,
                               sizeof(noAllocation))
          == noErr);
    check(host.initialize() == noErr);
    check(host.outputs.size() == 3);
    feedNullBuffers(host.unit, 1);

    fillRamp(host.inputs[0]);

    for (auto& bus: host.outputs)
        bus.fill(-1.f);

    check(host.render(maxBlock, true, 0) == noErr);
    host.sampleTime -= maxBlock;
    check(host.render(maxBlock, true, 2) == noErr);

    auto& plugin = host.plugin();
    check(plugin.processed == 1);
    check(plugin.nullChannels == 0);
    check(plugin.narrowBuses == 0);
    check(plugin.loudSidechainSamples == 0);

    for (auto ch = 0; ch < 2; ++ch)
        for (auto s = 0; s < maxBlock; ++s)
            check(host.outputs[0].storage[ch][s] == host.inputs[0].storage[ch][s]);

    for (const auto& channel: host.outputs[2].storage)
        for (auto s = 0; s < maxBlock; ++s)
            check(channel[s] == 3.f);
};

auto tRenderLimits = test("AU/aRenderOutsideTheContractIsRefused") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);
    host.outputs.emplace_back(2);

    check(host.render(maxBlock) == kAudioUnitErr_Uninitialized);
    check(host.plugin().processed == 0);

    check(host.initialize() == noErr);
    check(host.render(maxBlock + 1) == kAudioUnitErr_TooManyFramesToProcess);
    check(host.plugin().processed == 0);

    check(host.render(0) == noErr);
};

auto tPlayhead = test("AU/thePlayheadCarriesTheTimelinePosition") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto transport = Transport {.sampleInTimeline = 96000.0};

    auto callbacks = HostCallbackInfo {};
    callbacks.hostUserData = &transport;
    callbacks.transportStateProc = &Transport::state;
    setHostCallbacks(host.unit, callbacks);

    host.sampleTime = 4800.0;
    check(host.render(maxBlock) == noErr);

    const auto& playhead = host.plugin().playhead;
    check(playhead.isValid && playhead.isPlaying);
    check(playhead.sampleTime == 96000);
};

// The v2 callback is preferred: only it says whether the host is recording.
auto tPlayheadRecording = test("AU/aV2TransportSaysTheHostIsRecording") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto transport = Transport {.sampleInTimeline = 96000.0, .recording = true};

    auto callbacks = HostCallbackInfo {};
    callbacks.hostUserData = &transport;
    callbacks.transportStateProc = &Transport::state;
    callbacks.transportStateProc2 = &Transport::state2;
    setHostCallbacks(host.unit, callbacks);

    check(host.render(maxBlock) == noErr);

    const auto& playhead = host.plugin().playhead;
    check(playhead.isValid && playhead.isPlaying && playhead.isRecording);
    check(playhead.isLooping);
    check(playhead.sampleTime == 96000);
    check(playhead.loopStartPpq == 4.0 && playhead.loopEndPpq == 8.0);
};

// A host with only the v1 callback can't say it records; the rest still lands.
auto tPlayheadV1 = test("AU/aV1TransportFillsAllButRecording") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto transport = Transport {.sampleInTimeline = 96000.0, .recording = true};

    auto callbacks = HostCallbackInfo {};
    callbacks.hostUserData = &transport;
    callbacks.transportStateProc = &Transport::state;
    setHostCallbacks(host.unit, callbacks);

    check(host.render(maxBlock) == noErr);

    const auto& playhead = host.plugin().playhead;
    check(playhead.isValid && playhead.isPlaying && !playhead.isRecording);
    check(playhead.isLooping);
    check(playhead.sampleTime == 96000);
    check(playhead.loopStartPpq == 4.0 && playhead.loopEndPpq == 8.0);
};

auto tPlayheadFallback = test("AU/withNoTransportThePlayheadIsTheStreamClock") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    host.sampleTime = 4800.0;

    check(host.render(maxBlock) == noErr);
    check(host.plugin().playhead.sampleTime == 4800);

    // No callbacks: nothing supplied, every value its default.
    const auto& playhead = host.plugin().playhead;
    check(playhead.bpm == 120.0 && !playhead.hasTempo);
    check(playhead.timeSignature.numerator == 4);
    check(playhead.timeSignature.denominator == 4 && !playhead.hasTimeSignature);
    check(playhead.ppqPosition == 0.0 && !playhead.hasPpqPosition);
    check(!playhead.hasBarStart && !playhead.hasLoopPoints);
};

auto tTwoOutputs = test("AU/everyOutputBusCarriesItsBlockWhicheverRendersFirst") = []
{
    auto standIn = ScopedStandIn<TwoOutputSynth>(Module::echoStandIn);
    auto host = UnitHost<TwoOutputSynth>("Echo");
    check(host.outputs.size() == 2);

    for (auto& bus: host.outputs)
        bus.fill(-1.f);

    check(host.render(maxBlock, true, 1) == noErr);
    host.sampleTime -= maxBlock;
    check(host.render(maxBlock, true, 0) == noErr);
    check(host.plugin().processed == 1);

    for (auto bus = 0; bus < 2; ++bus)
        for (const auto& channel: host.outputs[bus].storage)
            for (auto s = 0; s < maxBlock; ++s)
                check(channel[s] == (bus == 0 ? 0.25f : 0.75f));
};

// kAudioUnitProperty_ElementName, nullopt when the element has none.
std::optional<std::string>
    elementNameOf(AudioUnit unit, AudioUnitScope scope, AudioUnitElement element)
{
    auto name = CFStringRef {};
    auto size = UInt32 {sizeof(name)};

    if (AudioUnitGetProperty(
            unit, kAudioUnitProperty_ElementName, scope, element, &name, &size)
            != noErr
        || name == nullptr)
        return std::nullopt;

    auto text = MakeASound::AU::toUtf8(name);
    CFRelease(name);
    return text;
}

// JUCE's AU names each element after its bus (AU_1.mm
// syncAudioUnitWithChannelSet), an empty name included, and leaves a bus with no
// channels unnamed; the SDK saves the names in ClassInfo's "element-name".
auto tElementNames = test("AU/eachElementIsNamedAfterItsBus") = []
{
    {
        auto gain = UnitHost<GainPlugin>("Gain", Start::Open);
        check(elementNameOf(gain.unit, kAudioUnitScope_Input, 0) == "Input");
        check(elementNameOf(gain.unit, kAudioUnitScope_Output, 0) == "Output");

        auto synth = UnitHost<SynthPlugin>("Echo", Start::Open);
        check(synth.elementCount(kAudioUnitScope_Input) == 0);
        check(elementNameOf(synth.unit, kAudioUnitScope_Output, 0) == "Output");
    }

    auto standIn = ScopedStandIn<NamedBusEffect>(Module::gainStandIn);
    auto host = UnitHost<NamedBusEffect>("Gain", Start::Open);
    check(host.elementCount(kAudioUnitScope_Input) == 2);
    check(host.elementCount(kAudioUnitScope_Output) == 3);

    using Names = std::vector<std::optional<std::string>>;

    auto namesOf = [&](AudioUnitScope scope)
    {
        auto names = Names {};

        for (auto element = UInt32 {}; element < host.elementCount(scope); ++element)
            names.push_back(elementNameOf(host.unit, scope, element));

        return names;
    };

    auto inputs = Names {"Main In", "Sidechain"};
    auto outputs = Names {"Main Out", "", std::nullopt};
    check(namesOf(kAudioUnitScope_Input) == inputs);
    check(namesOf(kAudioUnitScope_Output) == outputs);

    // In ClassInfo: {"1": {"0": "Main In", "1": "Sidechain"}, "2": {...}}.
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(host));
    auto* dictionary = static_cast<CFDictionaryRef>(info.value);
    auto* saved = static_cast<CFDictionaryRef>(
        CFDictionaryGetValue(dictionary, CFSTR(kAUPresetElementNameKey)));
    check(saved != nullptr && CFGetTypeID(saved) == CFDictionaryGetTypeID());

    if (saved == nullptr)
        return;

    auto* input =
        static_cast<CFDictionaryRef>(CFDictionaryGetValue(saved, CFSTR("1")));
    auto* output =
        static_cast<CFDictionaryRef>(CFDictionaryGetValue(saved, CFSTR("2")));
    check(input != nullptr && CFDictionaryGetCount(input) == 2);
    check(output != nullptr && CFDictionaryGetCount(output) == 2);

    if (input == nullptr)
        return;

    auto* sidechain =
        static_cast<CFStringRef>(CFDictionaryGetValue(input, CFSTR("1")));
    check(MakeASound::AU::toUtf8(sidechain) == "Sidechain");
};

std::vector<AudioUnitParameterID> parameterListOf(AudioUnit unit)
{
    auto size = UInt32 {};
    auto writable = Boolean {};
    AudioUnitGetPropertyInfo(unit,
                             kAudioUnitProperty_ParameterList,
                             kAudioUnitScope_Global,
                             0,
                             &size,
                             &writable);

    auto ids =
        std::vector<AudioUnitParameterID>(size / sizeof(AudioUnitParameterID));
    AudioUnitGetProperty(unit,
                         kAudioUnitProperty_ParameterList,
                         kAudioUnitScope_Global,
                         0,
                         ids.data(),
                         &size);
    return ids;
}

// JUCE's order: by (versionHint, host id).
std::vector<AudioUnitParameterID> expectedListOrder(const ParameterList& list)
{
    auto keyed = std::vector<std::pair<int, AudioUnitParameterID>> {};

    for (auto i = 0; i < list.size(); ++i)
        if (list.isHostExposed(i))
            keyed.emplace_back(list[i].versionHint(), list.entry(i).hostId);

    std::sort(keyed.begin(), keyed.end());

    auto ids = std::vector<AudioUnitParameterID> {};

    for (const auto& [hint, id]: keyed)
        ids.push_back(id);

    return ids;
}

// The value an AU host reads and writes: plain, or 0..1 for a curve no display
// flag draws.
float hostSpace(const Parameter& param, float plain)
{
    return param.curve() == Parameter::Curve::Other ? param.toNormalized(plain)
                                                    : plain;
}

auto tParameterList =
    test("AU/theParameterListIsOrderedByVersionHintThenHostId") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    const auto& list = host.plugin().parameters();

    auto expected = expectedListOrder(list);
    check(parameterListOf(host.unit) == expected);

    auto size = UInt32 {};
    auto writable = Boolean {};
    check(AudioUnitGetPropertyInfo(host.unit,
                                   kAudioUnitProperty_ParameterList,
                                   kAudioUnitScope_Global,
                                   0,
                                   &size,
                                   &writable)
          == noErr);

    auto ids =
        std::vector<AudioUnitParameterID>(size / sizeof(AudioUnitParameterID));
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_ParameterList,
                               kAudioUnitScope_Global,
                               0,
                               ids.data(),
                               &size)
          == noErr);

    check(static_cast<int>(ids.size()) == list.size());
    check(ids == expected);

    auto free = AudioUnitParameterID {12345};
    check(list.indexOfHostId(free) < 0);
    check(host.hostWrites(free, 0.5f) == kAudioUnitErr_InvalidParameter);
};

auto tParameterAdded =
    test("AU/aParameterAddedWithAHigherHintKeepsEveryOldIndex") = []
{
    auto older = std::vector<AudioUnitParameterID> {};

    {
        auto host = UnitHost<GainPlugin>("Gain");
        older = parameterListOf(host.unit);
    }

    auto newer = ScopedStandIn<NewerGainPlugin>(Module::gainStandIn);
    auto host = UnitHost<NewerGainPlugin>("Gain");
    auto ids = parameterListOf(host.unit);

    // Drive is declared second but carries hint 2, so it is listed last.
    check(ids.size() == older.size() + 1);
    check(std::equal(older.begin(), older.end(), ids.begin()));
    check(ids.back() == host.hostIdOf(host.plugin().params.drive));
};

auto tParameterInfo = test("AU/parameterInfoMirrorsTheList") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    const auto& list = host.plugin().parameters();
    const auto& params = host.plugin().params;

    for (auto i = 0; i < list.size(); ++i)
    {
        const auto& entry = list.entry(i);
        const auto& param = list[i];

        auto info = AudioUnitParameterInfo {};
        auto size = UInt32 {sizeof(info)};
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterInfo,
                                   kAudioUnitScope_Global,
                                   entry.hostId,
                                   &info,
                                   &size)
              == noErr);

        check((info.flags & kAudioUnitParameterFlag_HasCFNameString) != 0);
        check(toUtf8(info.cfNameString) == entry.displayName);

        if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0)
            CFRelease(info.cfNameString);

        // The cutoff's skew is no display flag's curve: 0..1.
        auto normalized = &param == &params.filter.cutoff;
        check(normalized == (param.curve() == Parameter::Curve::Other));
        check(info.minValue == (normalized ? 0.f : param.minValue()));
        check(info.maxValue == (normalized ? 1.f : param.maxValue()));
        check(info.defaultValue == hostSpace(param, param.defaultValue()));
        check((info.flags & kAudioUnitParameterFlag_IsReadable) != 0);
        check((info.flags & kAudioUnitParameterFlag_IsWritable) != 0);
        check((info.flags & kAudioUnitParameterFlag_IsHighResolution) != 0);
        check((info.flags & kAudioUnitParameterFlag_DisplayMask) == 0);
        check((info.flags & kAudioUnitParameterFlag_ValuesHaveStrings) != 0);

        auto expectedUnit = &param == &params.mode ? kAudioUnitParameterUnit_Indexed
                            : &param == &params.bypass
                                ? kAudioUnitParameterUnit_Boolean
                                : kAudioUnitParameterUnit_Generic;
        check(info.unit == expectedUnit);

        check(near(host.hostValue(entry.hostId),
                   hostSpace(param, param.defaultValue())));
    }

    auto info = AudioUnitParameterInfo {};
    auto size = UInt32 {sizeof(info)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_ParameterInfo,
                               kAudioUnitScope_Global,
                               12345,
                               &info,
                               &size)
          != noErr);
};

// Logic asks a parameter for its text only when it says it has strings.
auto tNativeStrings = test("AU/everyNativeParameterHasStrings") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    const auto& cutoff = host.plugin().params.filter.cutoff;
    check(cutoff.curve() == Parameter::Curve::Other);

    auto ids = parameterListOf(host.unit);
    check(!ids.empty());

    for (auto id: ids)
    {
        auto info = AudioUnitParameterInfo {};
        auto size = UInt32 {sizeof(info)};
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterInfo,
                                   kAudioUnitScope_Global,
                                   id,
                                   &info,
                                   &size)
              == noErr);
        check((info.flags & kAudioUnitParameterFlag_ValuesHaveStrings) != 0);

        if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0)
            CFRelease(info.cfNameString);
    }

    auto plain = cutoff.toPlain(0.4f);
    auto value = 0.4f;
    auto toText = AudioUnitParameterStringFromValue {};
    toText.inParamID = host.hostIdOf(cutoff);
    toText.inValue = &value;
    auto size = UInt32 {sizeof(toText)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_ParameterStringFromValue,
                               kAudioUnitScope_Global,
                               0,
                               &toText,
                               &size)
          == noErr);

    auto text = CFOwned<CFStringRef>(toText.outString);
    check(toUtf8(text.value) == cutoff.valueToText(plain));
};

struct HintParams : ParameterGroup
{
    HintParams() { add(b, a, hidden, c, unset); }

    FloatParam b {"B", 0.f, 1.f, 0.f, {.hostId = 20, .versionHint = 1}};
    FloatParam a {"A", 0.f, 1.f, 0.f, {.hostId = 30, .versionHint = 1}};
    FloatParam hidden {"Hidden", 0.f, 1.f, 0.f, {.automatable = false, .hostId = 5}};
    FloatParam c {"C", 0.f, 1.f, 0.f, {.hostId = 10, .versionHint = 2}};
    FloatParam unset {"Unset", 0.f, 1.f, 0.f, {.hostId = 40}};
};

// The two pieces the adapter's list and its debug assert are made of.
auto tListOrder = test("AU/theListOrderAndTheUnhintedLookup") = []
{
    auto params = HintParams {};
    auto list = ParameterList {params};
    auto at = [&](const Parameter& param) { return list.indexOf(&param); };

    // (hint, host id): the unset one first, then hint 1 by id, then hint 2;
    // the hidden one is not the host's.
    auto order = AU::parameterListOrder(list);
    check(order.size() == 4);
    check(order[0] == at(params.unset));
    check(order[1] == at(params.b));
    check(order[2] == at(params.a));
    check(order[3] == at(params.c));

    check(AU::firstUnhintedParameter(list, -1) == at(params.unset));
    check(AU::firstUnhintedParameter(list, at(params.unset)) == -1);
};

auto tCurves = test("AU/aCurveIsADisplayFlagOrTheRangeIsZeroToOne") = []
{
    auto curves = ScopedStandIn<CurvePlugin>(Module::gainStandIn);
    auto host = UnitHost<CurvePlugin>("Gain");
    auto& params = host.plugin().params;

    auto infoOf = [&](const Parameter& param)
    {
        auto info = AudioUnitParameterInfo {};
        auto size = UInt32 {sizeof(info)};
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterInfo,
                                   kAudioUnitScope_Global,
                                   host.hostIdOf(param),
                                   &info,
                                   &size)
              == noErr);

        if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0)
            CFRelease(info.cfNameString);

        return info;
    };

    struct Flagged
    {
        FloatParam* param;
        AudioUnitParameterOptions flag;
    };

    // The plain range, and the host's own maths for the flag lands where the
    // parameter's does.
    for (auto [param, flag]:
         {Flagged {&params.squareRoot, kAudioUnitParameterFlag_DisplaySquareRoot},
          Flagged {&params.squared, kAudioUnitParameterFlag_DisplaySquared},
          Flagged {&params.cubed, kAudioUnitParameterFlag_DisplayCubed},
          Flagged {&params.cubeRoot, kAudioUnitParameterFlag_DisplayCubeRoot}})
    {
        auto info = infoOf(*param);
        check((info.flags & kAudioUnitParameterFlag_DisplayMask) == flag);
        check(info.minValue == param->minValue());
        check(info.maxValue == param->maxValue());
        check(info.unit == kAudioUnitParameterUnit_Generic);

        auto auParam = AudioUnitParameter {
            host.unit, host.hostIdOf(*param), kAudioUnitScope_Global, 0};

        for (auto position: {0.1f, 0.25f, 0.5f, 0.8f})
        {
            auto plain = param->toPlain(position);
            check(near(AUParameterValueToLinear(plain, &auParam),
                       param->toNormalized(plain),
                       1e-4));
        }
    }

    // No flag draws these: 0..1, and every value crosses in that space.
    for (auto* param: {&params.symmetric, &params.skewed})
    {
        auto info = infoOf(*param);
        auto id = host.hostIdOf(*param);
        check((info.flags & kAudioUnitParameterFlag_DisplayMask) == 0);
        check(info.minValue == 0.f && info.maxValue == 1.f);
        check(info.defaultValue == param->toNormalized(param->defaultValue()));

        check(host.hostWrites(id, 0.3f) == noErr);
        check(param->getValue() == param->toPlain(0.3f));
        check(host.render(maxBlock) == noErr);
        check(host.hostValue(id) == 0.3f);

        param->setValue(param->toPlain(0.7f));
        check(host.render(maxBlock) == noErr);
        check(near(host.hostValue(id), param->toNormalized(param->getValue())));

        auto plain = param->toPlain(0.7f);
        auto toText = AudioUnitParameterStringFromValue {};
        auto value = 0.7f;
        toText.inParamID = id;
        toText.inValue = &value;
        auto size = UInt32 {sizeof(toText)};
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterStringFromValue,
                                   kAudioUnitScope_Global,
                                   0,
                                   &toText,
                                   &size)
              == noErr);
        auto text = CFOwned<CFStringRef>(toText.outString);
        check(toUtf8(text.value) == param->valueToText(plain));
    }

    // Indexed only where each step is a whole number apart.
    check(infoOf(params.steppedFloat).unit == kAudioUnitParameterUnit_Generic);
    check(infoOf(params.wholeFloat).unit == kAudioUnitParameterUnit_Indexed);
    check(infoOf(params.count).unit == kAudioUnitParameterUnit_Indexed);
    check(infoOf(params.count).maxValue == 8.f);

    for (auto* param: std::initializer_list<const Parameter*> {
             &params.steppedFloat, &params.wholeFloat, &params.count})
        check((infoOf(*param).flags & kAudioUnitParameterFlag_IsHighResolution)
              != 0);
};

auto tValueStrings = test("AU/valueStringsNameAChoicesSteps") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;

    auto copyStrings = [&](const Parameter& param, OSStatus& result)
    {
        auto strings = CFArrayRef {};
        auto size = UInt32 {sizeof(strings)};
        result = AudioUnitGetProperty(host.unit,
                                      kAudioUnitProperty_ParameterValueStrings,
                                      kAudioUnitScope_Global,
                                      host.hostIdOf(param),
                                      &strings,
                                      &size);
        return strings;
    };

    auto result = OSStatus {};
    auto modes = CFOwned<CFArrayRef>(copyStrings(params.mode, result));
    check(result == noErr && modes.value != nullptr);
    check(CFArrayGetCount(modes.value) == 3);

    auto names = std::array<std::string, 3> {"Clean", "Warm", "Hot"};

    for (auto i = 0; i < 3; ++i)
        check(
            toUtf8(static_cast<CFStringRef>(CFArrayGetValueAtIndex(modes.value, i)))
            == names[i]);

    auto bypass = CFOwned<CFArrayRef>(copyStrings(params.bypass, result));
    check(result == noErr && CFArrayGetCount(bypass.value) == 2);

    copyStrings(params.gain, result);
    check(result != noErr);
};

auto tTextConversions = test("AU/textAndValuesGoThroughTheParameter") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;

    for (auto* param: std::initializer_list<Parameter*> {
             &params.gain, &params.filter.cutoff, &params.mode})
    {
        auto plain = param->toPlain(0.4f);
        auto value = hostSpace(*param, plain);

        auto toText = AudioUnitParameterStringFromValue {};
        toText.inParamID = host.hostIdOf(*param);
        toText.inValue = &value;
        auto size = UInt32 {sizeof(toText)};
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterStringFromValue,
                                   kAudioUnitScope_Global,
                                   0,
                                   &toText,
                                   &size)
              == noErr);

        auto text = CFOwned<CFStringRef>(toText.outString);
        auto expected = param->valueToText(plain);
        check(toUtf8(text.value) == expected);

        auto fromText = AudioUnitParameterValueFromString {};
        fromText.inParamID = toText.inParamID;
        fromText.inString = text.value;
        size = sizeof(fromText);
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterValueFromString,
                                   kAudioUnitScope_Global,
                                   0,
                                   &fromText,
                                   &size)
              == noErr);
        check(near(fromText.outValue,
                   hostSpace(*param, param->textToValue(expected)),
                   1e-2));
    }

    params.gain.setValue(-3.f);

    auto current = AudioUnitParameterStringFromValue {};
    current.inParamID = host.hostIdOf(params.gain);
    auto size = UInt32 {sizeof(current)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_ParameterStringFromValue,
                               kAudioUnitScope_Global,
                               0,
                               &current,
                               &size)
          == noErr);

    auto text = CFOwned<CFStringRef>(current.outString);
    check(toUtf8(text.value) == params.gain.valueToText(-3.f));
};

auto tTextNotANumber = test("AU/textThatIsNoNumberKeepsTheCurrentValue") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& width = host.plugin().params.width;
    width.setValue(0.7f);

    for (auto* typed: {CFSTR("nan"), CFSTR("inf")})
    {
        auto fromText = AudioUnitParameterValueFromString {};
        fromText.inParamID = host.hostIdOf(width);
        fromText.inString = typed;
        auto size = UInt32 {sizeof(fromText)};
        check(AudioUnitGetProperty(host.unit,
                                   kAudioUnitProperty_ParameterValueFromString,
                                   kAudioUnitScope_Global,
                                   0,
                                   &fromText,
                                   &size)
              == noErr);
        check(near(fromText.outValue, 0.7f));
    }
};

auto tOffGrid = test("AU/anOffGridHostWriteIsRetainedAsWritten") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);
    auto& mode = host.plugin().params.mode;
    auto modeId = host.hostIdOf(mode);

    check(host.hostWrites(modeId, 1.4f) == noErr);
    check(host.initialize() == noErr);

    check(host.hostValue(modeId) == 1.4f);
    check(mode.getIndex() == 1);

    check(host.render(maxBlock) == noErr);
    check(host.hostValue(modeId) == 1.4f);
    check(mode.getIndex() == 1);
};

auto tPluginMoves = test("AU/aValueThePluginMovesIsMirroredToTheHost") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto gainId = host.hostIdOf(gain);

    gain.setValue(-9.f);
    check(host.render(maxBlock) == noErr);
    check(near(host.hostValue(gainId), -9.f));

    check(host.hostWrites(gainId, -4.f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(near(gain.getValue(), -4.f));
};

auto tEditGate = test("AU/aHeldParameterDropsTheHostWrite") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto gainId = host.hostIdOf(gain);
    auto& listener = *host.plugin().hostEditListener();
    check(host.render(maxBlock) == noErr);

    listener.beginParameterEdit(0);
    gain.setValue(-20.f);
    listener.performParameterEdit(0, gain.getNormalized());
    check(near(host.hostValue(gainId), -20.f));

    check(host.hostWrites(gainId, -3.f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(near(gain.getValue(), -20.f));
    check(near(host.hostValue(gainId), -20.f));

    listener.endParameterEdit(0);

    check(host.hostWrites(gainId, -5.f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(near(gain.getValue(), -5.f));
};

struct GestureLog
{
    std::vector<AudioUnitEventType> types;
    std::vector<AudioUnitParameterID> ids;
    std::vector<float> values;
};

void recordGesture(void* userData,
                   void*,
                   const AudioUnitEvent* event,
                   UInt64,
                   AudioUnitParameterValue value)
{
    auto& log = *static_cast<GestureLog*>(userData);
    log.types.push_back(event->mEventType);
    log.ids.push_back(event->mArgument.mParameter.mParameterID);
    log.values.push_back(value);
}

auto tGestures = test("AU/gesturesReachAnEventListener") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto gainId = host.hostIdOf(gain);
    auto log = GestureLog {};

    auto listener = AUEventListenerRef {};
    check(AUEventListenerCreate(&recordGesture,
                                &log,
                                CFRunLoopGetCurrent(),
                                kCFRunLoopDefaultMode,
                                0.0,
                                0.0,
                                &listener)
          == noErr);

    for (auto type: {kAudioUnitEvent_BeginParameterChangeGesture,
                     kAudioUnitEvent_ParameterValueChange,
                     kAudioUnitEvent_EndParameterChangeGesture})
    {
        auto event = AudioUnitEvent {};
        event.mEventType = type;
        event.mArgument.mParameter = {host.unit, gainId, kAudioUnitScope_Global, 0};
        check(AUEventListenerAddEventType(listener, &log, &event) == noErr);
    }

    auto& edits = *host.plugin().hostEditListener();
    edits.beginParameterEdit(0);
    gain.setValue(-15.f);
    edits.performParameterEdit(0, gain.getNormalized());
    edits.endParameterEdit(0);

    check(pumpUntil([&] { return log.types.size() >= 3; }));

    check(log.types.size() == 3);
    check(log.types[0] == kAudioUnitEvent_BeginParameterChangeGesture);
    check(log.types[1] == kAudioUnitEvent_ParameterValueChange);
    check(log.types[2] == kAudioUnitEvent_EndParameterChangeGesture);
    check(std::all_of(
        log.ids.begin(), log.ids.end(), [&](auto id) { return id == gainId; }));
    check(near(log.values[1], -15.f));

    AUListenerDispose(listener);
};

auto tStateRoundTrip = test("AU/stateRoundTripsThroughClassInfo") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    source.plugin().state.preset = "Saved";
    source.plugin().state.markChanged();
    pumpUntil([&] { return source.plugin().isStateSnapshotCurrent(); });

    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    check(CFGetTypeID(info.value) == CFDictionaryGetTypeID());

    auto* dictionary = static_cast<CFDictionaryRef>(info.value);
    auto* document = CFDictionaryGetValue(dictionary, CFSTR("MakeASoundState"));
    check(document != nullptr && CFGetTypeID(document) == CFDataGetTypeID());

    auto target = UnitHost<GainPlugin>("Gain");
    check(restoreClassInfo(target, info.value) == noErr);

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(near(params.filter.cutoff.getValue(), 440.f, 1e-2));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());
    check(near(params.width.getValue(), 0.9f));
    check(pumpUntil([&] { return target.plugin().state.preset == "Saved"; }));

    check(near(target.hostValue(target.hostIdOf(params.gain)), -12.f));
    check(near(target.hostValue(target.hostIdOf(params.mode)), 2.f));
};

auto tStateFromDocument = test("AU/classInfoFromDocumentRestoresLikeClassInfo") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    auto target = UnitHost<GainPlugin>("Gain");

    auto size = UInt32 {};
    auto writable = Boolean {};
    check(AudioUnitGetPropertyInfo(target.unit,
                                   kAudioUnitProperty_ClassInfoFromDocument,
                                   kAudioUnitScope_Global,
                                   0,
                                   &size,
                                   &writable)
          == noErr);
    check(size == sizeof(CFPropertyListRef) && writable);

    check(AudioUnitSetProperty(target.unit,
                               kAudioUnitProperty_ClassInfoFromDocument,
                               kAudioUnitScope_Global,
                               0,
                               &info.value,
                               sizeof(info.value))
          == noErr);

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(params.mode.getIndex() == 2);
    check(near(params.width.getValue(), 0.9f));
    check(near(target.hostValue(target.hostIdOf(params.gain)), -12.f));
};

auto tStateHostWrite = test("AU/aHostWriteBeforeAnyRenderIsSaved") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    check(source.hostWrites(source.hostIdOf(source.plugin().params.gain), -7.f)
          == noErr);

    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    auto target = UnitHost<GainPlugin>("Gain");
    check(restoreClassInfo(target, info.value) == noErr);
    check(near(target.plugin().params.gain.getValue(), -7.f));
};

// JUCE's AU writes nothing back on Initialize, and a port's default state must be
// its JUCE build's bytes: the host-space round trip of a value the host never
// wrote (normalized and back, or times the maximum and back) can move it by an
// ulp, so Initialize leaves a value the host holds as the plugin's alone.
auto tInitializeKeepsDefaults =
    test("AU/initializeWithNoHostWriteKeepsEveryValueBitForBit") = []
{
    auto components =
        std::vector<std::pair<AudioComponent, const PluginDescription*>> {
            {componentFor("Gain"), &pluginFor("Gain")},
            {componentFor("Echo"), &pluginFor("Echo")},
            {portComponentFor(IdScheme::JUCE),
             &JucePort::description(IdScheme::JUCE)},
            {portComponentFor(IdScheme::JUCELegacyIndex),
             &JucePort::description(IdScheme::JUCELegacyIndex)},
            {twinGroupsComponent(), &JucePort::twinGroupsDescription()},
            {absentChannelsComponent(), &JucePort::absentChannelsDescription()}};

    auto roundTripsThatMove = 0;

    for (const auto& [component, description]: components)
    {
        auto host = UnitHost<Plugin>(component, Start::Open);
        const auto& list = host.plugin().parameters();
        auto space = AU::ParameterSpace(*description);
        auto before = std::vector<float> {};

        for (auto i = 0; i < list.size(); ++i)
        {
            auto plain = list[i].getValue();
            before.push_back(plain);

            if (space.fromHost(list.entry(i), space.toHost(list.entry(i), plain))
                != plain)
                ++roundTripsThatMove;
        }

        check(host.initialize() == noErr);
        check(host.render(maxBlock) == noErr);

        for (auto i = 0; i < list.size(); ++i)
        {
            auto value = std::bit_cast<uint32_t>(list[i].getValue());
            check(value == std::bit_cast<uint32_t>(before[i]));
            check(value == std::bit_cast<uint32_t>(list[i].defaultValue()));
        }
    }

    // Otherwise the case proves nothing.
    check(roundTripsThatMove > 0);
};

auto tStateInserted = test("AU/aParameterInsertedMidListKeepsTheOthers") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    auto newer = ScopedStandIn<NewerGainPlugin>(Module::gainStandIn);
    auto target = UnitHost<NewerGainPlugin>("Gain");
    check(restoreClassInfo(target, info.value) == noErr);

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(near(params.drive.getValue(), 0.25f));
    check(near(params.filter.cutoff.getValue(), 440.f, 1e-2));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());

    check(near(target.hostValue(target.hostIdOf(params.drive)), 0.25f));
    check(near(target.hostValue(target.hostIdOf(params.gain)), -12.f));
};

auto tStateOtherSubtype = test("AU/classInfoFromAnotherSubtypeIsRefused") = []
{
    auto gain = UnitHost<GainPlugin>("Gain");
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(gain));

    auto echo = UnitHost<SynthPlugin>("Echo");
    echo.plugin().params.level.setValue(0.8f);
    check(restoreClassInfo(echo, info.value) != noErr);
    check(near(echo.plugin().params.level.getValue(), 0.8f));
};

auto tSaveOffThread = test("AU/aSaveFromAWorkerReturnsWhileTheMainThreadSpins") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    host.plugin().params.gain.setValue(-6.f);

    auto info = CFPropertyListRef {};
    auto result = OSStatus {-1};
    auto done = std::atomic<bool> {false};

    auto saver = eacp::Threads::Thread(
        [&]
        {
            auto size = UInt32 {sizeof(info)};
            result = AudioUnitGetProperty(host.unit,
                                          kAudioUnitProperty_ClassInfo,
                                          kAudioUnitScope_Global,
                                          0,
                                          &info,
                                          &size);
            done = true;
        });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (!done && std::chrono::steady_clock::now() < deadline)
        eacp::Threads::yieldCurrentThread();

    check(done.load());
    saver.join();
    check(result == noErr && info != nullptr);

    auto owned = CFOwned<CFPropertyListRef>(info);
    auto target = UnitHost<GainPlugin>("Gain");
    check(restoreClassInfo(target, owned.value) == noErr);
    check(near(target.plugin().params.gain.getValue(), -6.f));
};

auto tNotes = test("AU/notesReachTheInstrumentAtTheirOffsets") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    check(MusicDeviceMIDIEvent(host.unit, 0x82, 64, 64, 10) == noErr);
    check(MusicDeviceMIDIEvent(host.unit, 0x92, 64, 96, 5) == noErr);
    check(host.render(maxBlock) == noErr);

    const auto& plugin = host.plugin();
    check(plugin.numEvents == 2);
    check(plugin.events[0].isNoteOn() && plugin.events[0].sampleOffset == 5);
    check(plugin.events[0].channel == 2);
    check(plugin.events[0].asNoteOn()->pitch == 64);
    check(near(plugin.events[0].asNoteOn()->velocity, 96.0 / 127.0));
    check(plugin.events[1].isNoteOff() && plugin.events[1].sampleOffset == 10);

    for (const auto& channel: host.outputs[0].storage)
        check(channel[maxBlock - 1] == 0.5f);

    check(MusicDeviceMIDIEvent(host.unit, 0x90, 60, 0, 3) == noErr);
    check(host.render(maxBlock) == noErr);
    check(plugin.numEvents == 1 && plugin.events[0].isNoteOff());
    check(plugin.events[0].sampleOffset == 3);
};

auto tMidiFromAnotherThread = test("AU/midiFromAnotherThreadIsNeverLost") = []
{
    auto counting = ScopedStandIn<CountingSynth>(Module::echoStandIn);
    auto host = UnitHost<CountingSynth>("Echo");
    constexpr auto numEvents = 200;
    auto done = std::atomic<bool> {false};

    auto sender = eacp::Threads::Thread(
        [&]
        {
            for (auto i = 0; i < numEvents; ++i)
            {
                MusicDeviceMIDIEvent(host.unit, 0xB0, 1, i % 128, 0);

                if (i % 8 == 0)
                    eacp::Threads::yieldCurrentThread();
            }

            done = true;
        });

    while (!done)
        check(host.render(maxBlock) == noErr);

    sender.join();
    check(host.render(maxBlock) == noErr);

    const auto& plugin = host.plugin();
    check(plugin.numValues == numEvents);

    for (auto i = 0; i < numEvents; ++i)
        check(plugin.values[i] == i % 128);
};

auto tChannelMode = test("AU/allNotesOffKeepsItsFrame") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    check(MusicDeviceMIDIEvent(host.unit, 0xB1, 123, 0, 7) == noErr);
    check(MusicDeviceMIDIEvent(host.unit, 0xB1, 120, 0, 9) == noErr);
    check(MusicDeviceMIDIEvent(host.unit, 0xB1, 74, 127, 11) == noErr);
    check(host.render(maxBlock) == noErr);

    const auto& plugin = host.plugin();
    check(plugin.numEvents == 3);

    auto controllers = std::array<int, 3> {123, 120, 74};
    auto offsets = std::array<int, 3> {7, 9, 11};

    for (auto i = 0; i < 3; ++i)
    {
        const auto* cc = plugin.events[i].asControlChange();
        check(cc != nullptr && cc->controller == controllers[i]);
        check(plugin.events[i].sampleOffset == offsets[i]);
        check(plugin.events[i].channel == 1);
    }

    check(near(plugin.events[2].asControlChange()->value, 1.0));
};

auto tOtherMessages = test("AU/bendPressureAndProgramReachTheInstrument") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    check(MusicDeviceMIDIEvent(host.unit, 0xE0, 0, 96, 1) == noErr);
    check(MusicDeviceMIDIEvent(host.unit, 0xD0, 64, 0, 2) == noErr);
    check(MusicDeviceMIDIEvent(host.unit, 0xA0, 60, 32, 3) == noErr);
    check(MusicDeviceMIDIEvent(host.unit, 0xC5, 10, 0, 4) == noErr);
    check(host.render(maxBlock) == noErr);

    const auto& plugin = host.plugin();
    check(plugin.numEvents == 4);
    check(plugin.events[0].isPitchBend());
    check(near(plugin.events[0].asPitchBend()->value, 0.5));
    check(plugin.events[1].isChannelAftertouch());
    check(near(plugin.events[1].asChannelAftertouch()->pressure, 64.0 / 127.0));
    check(plugin.events[2].sampleOffset == 3);

    const auto* program = plugin.events[3].asProgramChange();
    check(program != nullptr && program->program == 10);
    check(plugin.events[3].channel == 5);
};

auto tSysEx = test("AU/sysExArrivesWhole") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");
    auto bytes = std::array<UInt8, 6> {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};

    check(MusicDeviceSysEx(host.unit, bytes.data(), bytes.size()) == noErr);
    check(host.render(maxBlock) == noErr);

    check(host.plugin().numEvents == 1);
    const auto* sysEx = host.plugin().events[0].asSysEx();
    check(sysEx != nullptr && sysEx->size == 6);
    check(std::equal(bytes.begin(), bytes.end(), sysEx->data.begin()));

    check(host.sent.size() == 1);
    check(host.sent[0].is({0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7}));
};

// Past MIDI::SysEx::inlineBytes: staged and pushed through the arenas, and out
// through the callback whole.
auto tLongSysEx = test("AU/aLongSysExArrivesWholeAndLeavesWhole") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");
    auto bytes = std::array<UInt8, 48> {};

    for (auto i = 0; i < static_cast<int>(bytes.size()); ++i)
        bytes[static_cast<size_t>(i)] = static_cast<UInt8>(i);

    bytes.front() = 0xF0;
    bytes.back() = 0xF7;

    check(MusicDeviceSysEx(host.unit, bytes.data(), bytes.size()) == noErr);
    check(host.render(maxBlock) == noErr);

    check(host.plugin().numEvents == 1);
    const auto* sysEx = host.plugin().events[0].asSysEx();
    check(sysEx != nullptr && sysEx->size == 48 && !sysEx->isInline());
    check(sysEx != nullptr
          && std::equal(bytes.begin(), bytes.end(), sysEx->begin()));

    check(host.sent.size() == 1 && host.sent[0].length == 48
          && std::equal(bytes.begin(), bytes.end(), host.sent[0].bytes.begin()));
};

auto tMidiOut = test("AU/echoedEventsLeaveThroughTheCallbackAtTheirOffsets") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    auto names = CFArrayRef {};
    auto size = UInt32 {sizeof(names)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_MIDIOutputCallbackInfo,
                               kAudioUnitScope_Global,
                               0,
                               &names,
                               &size)
          == noErr);

    auto owned = CFOwned<CFArrayRef>(names);
    check(CFArrayGetCount(names) == 1);
    check(toUtf8(static_cast<CFStringRef>(CFArrayGetValueAtIndex(names, 0)))
          == "MIDI Out");

    MusicDeviceMIDIEvent(host.unit, 0x92, 64, 96, 5);
    MusicDeviceMIDIEvent(host.unit, 0x82, 64, 64, 10);
    MusicDeviceMIDIEvent(host.unit, 0xB3, 123, 0, 12);
    check(host.render(maxBlock) == noErr);

    check(host.midiCallbacks == 1);
    check(host.sent.size() == 3);
    check(host.sent[0].bus == 0 && host.sent[0].offset == 5);
    check(host.sent[0].is({0x92, 64, 96}));
    check(host.sent[1].offset == 10 && host.sent[1].is({0x82, 64, 64}));
    check(host.sent[2].offset == 12 && host.sent[2].is({0xB3, 123, 0}));

    check(host.render(maxBlock) == noErr);
    check(host.midiCallbacks == 1);

    auto gain = UnitHost<GainPlugin>("Gain");
    check(!gain.hasMidiOut());
};

auto tNoMidiCallback = test("AU/noMidiCallbackNoCrash") = []
{
    auto host = UnitHost<SynthPlugin>("Echo", Start::Open);
    host.collectMidi = false;
    check(host.initialize() == noErr);

    MusicDeviceMIDIEvent(host.unit, 0x90, 60, 100, 0);
    check(host.render(maxBlock) == noErr);
    check(host.plugin().numEvents == 1);
    check(host.sent.empty());
};

auto tReset = test("AU/resetSilencesAHeldNote") = []
{
    auto holding = ScopedStandIn<HoldingSynth>(Module::echoStandIn);
    auto host = UnitHost<HoldingSynth>("Echo");

    MusicDeviceMIDIEvent(host.unit, 0x90, 60, 100, 0);
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][maxBlock - 1] == 1.f);

    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][0] == 1.f);

    auto resets = host.plugin().resets;
    check(AudioUnitReset(host.unit, kAudioUnitScope_Global, 0) == noErr);
    check(host.render(maxBlock) == noErr);

    check(host.plugin().resets == resets + 1);
    check(host.outputs[0].storage[0][0] == 0.f);
    check(host.outputs[0].storage[1][maxBlock - 1] == 0.f);
};

auto tResetFirst = test("AU/aResetBeforeAnyRenderIsHarmless") = []
{
    auto holding = ScopedStandIn<HoldingSynth>(Module::echoStandIn);
    auto host = UnitHost<HoldingSynth>("Echo");

    check(AudioUnitReset(host.unit, kAudioUnitScope_Global, 0) == noErr);
    host.outputs[0].fill(-1.f);
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][0] == 0.f);

    MusicDeviceMIDIEvent(host.unit, 0x90, 60, 100, 0);
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][0] == 1.f);
};

struct PropertyLog
{
    int latency = 0;
    int tail = 0;
    int parameterList = 0;
    int bypass = 0;
    int classInfo = 0;
};

void recordProperty(void* refCon,
                    AudioUnit,
                    AudioUnitPropertyID id,
                    AudioUnitScope scope,
                    AudioUnitElement element)
{
    auto& log = *static_cast<PropertyLog*>(refCon);

    if (id == kAudioUnitProperty_Latency)
        ++log.latency;
    else if (id == kAudioUnitProperty_TailTime && scope == kAudioUnitScope_Global
             && element == 0)
        ++log.tail;
    else if (id == kAudioUnitProperty_ParameterList)
        ++log.parameterList;
    else if (id == kAudioUnitProperty_BypassEffect)
        ++log.bypass;
    else if (id == kAudioUnitProperty_ClassInfo)
        ++log.classInfo;
}

template <typename P>
double latencySeconds(UnitHost<P>& host)
{
    auto seconds = Float64 {};
    auto size = UInt32 {sizeof(seconds)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_Latency,
                               kAudioUnitScope_Global,
                               0,
                               &seconds,
                               &size)
          == noErr);
    return seconds;
}

auto tLatency = test("AU/aLatencyChangeIsPostedOnceTheHostHasABaseline") = []
{
    auto latency = ScopedStandIn<LatencyPlugin>(Module::gainStandIn);
    auto host = UnitHost<LatencyPlugin>("Gain");
    auto& plugin = host.plugin();
    auto log = PropertyLog {};

    for (auto id: {kAudioUnitProperty_Latency, kAudioUnitProperty_ParameterList})
        check(AudioUnitAddPropertyListener(host.unit, id, &recordProperty, &log)
              == noErr);

    plugin.params.latency.setValue(480.f);
    plugin.announceLatency();
    check(log.latency == 0);

    check(near(latencySeconds(host), 480.0 / sampleRate));

    plugin.params.latency.setValue(240.f);
    plugin.announceLatency();
    check(log.latency == 1);

    plugin.announceLatency();
    check(log.latency == 1);

    auto& edits = *plugin.hostEditListener();
    edits.beginParameterEdit(0);
    plugin.params.latency.setValue(96.f);
    edits.performParameterEdit(0, plugin.params.latency.getNormalized());
    edits.endParameterEdit(0);
    check(log.latency == 2);

    check(host.hostWrites(host.hostIdOf(plugin.params.latency), 128.f) == noErr);
    check(log.latency == 3);
    check(near(latencySeconds(host), 128.0 / sampleRate));

    auto other = UnitHost<LatencyPlugin>("Gain");
    other.plugin().params.latency.setValue(700.f);
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(other));

    check(restoreClassInfo(host, info.value) == noErr);
    check(log.latency == 4);
    check(near(latencySeconds(host), 700.0 / sampleRate));

    auto tail = Float64 {-1.0};
    auto size = UInt32 {sizeof(tail)};
    plugin.tail = 4800;
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_TailTime,
                               kAudioUnitScope_Global,
                               0,
                               &tail,
                               &size)
          == noErr);
    check(near(tail, 0.1));

    plugin.tail = Plugin::infiniteTail;
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_TailTime,
                               kAudioUnitScope_Global,
                               0,
                               &tail,
                               &size)
          == noErr);
    check(std::isinf(tail) && tail > 0.0);

    plugin.notifyHostParameterInfoChanged();
    check(log.parameterList == 1);
};

auto tTailChange = test("AU/aTailChangeIsPostedAndReadBack") = []
{
    auto standIn = ScopedStandIn<LatencyPlugin>(Module::gainStandIn);
    auto host = UnitHost<LatencyPlugin>("Gain");
    auto& plugin = host.plugin();
    auto log = PropertyLog {};

    for (auto id: {kAudioUnitProperty_TailTime, kAudioUnitProperty_Latency})
        check(AudioUnitAddPropertyListener(host.unit, id, &recordProperty, &log)
              == noErr);

    plugin.tail = 4800;
    plugin.notifyHostTailChanged();
    check(log.tail == 1);
    check(log.latency == 0);

    auto tail = Float64 {-1.0};
    auto size = UInt32 {sizeof(tail)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_TailTime,
                               kAudioUnitScope_Global,
                               0,
                               &tail,
                               &size)
          == noErr);
    check(near(tail, 4800.0 / sampleRate));
};

template <typename P>
OSStatus bypassInfo(UnitHost<P>& host, UInt32& size, Boolean& writable)
{
    return AudioUnitGetPropertyInfo(host.unit,
                                    kAudioUnitProperty_BypassEffect,
                                    kAudioUnitScope_Global,
                                    0,
                                    &size,
                                    &writable);
}

template <typename P>
UInt32 readBypass(UnitHost<P>& host)
{
    auto value = UInt32 {7};
    auto size = UInt32 {sizeof(value)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_BypassEffect,
                               kAudioUnitScope_Global,
                               0,
                               &value,
                               &size)
          == noErr);
    return value;
}

template <typename P>
OSStatus writeBypass(UnitHost<P>& host, UInt32 value)
{
    return AudioUnitSetProperty(host.unit,
                                kAudioUnitProperty_BypassEffect,
                                kAudioUnitScope_Global,
                                0,
                                &value,
                                sizeof(value));
}

template <typename P>
void listenForBypass(UnitHost<P>& host, PropertyLog& log)
{
    check(AudioUnitAddPropertyListener(
              host.unit, kAudioUnitProperty_BypassEffect, &recordProperty, &log)
          == noErr);
}

auto tBypassAnswered = test("AU/bypassIsAnsweredOnlyWithABypassParameter") = []
{
    auto gain = UnitHost<GainPlugin>("Gain");
    auto size = UInt32 {};
    auto writable = Boolean {};

    check(bypassInfo(gain, size, writable) == noErr);
    check(size == sizeof(UInt32));
    check(writable);

    auto echo = UnitHost<SynthPlugin>("Echo");
    check(bypassInfo(echo, size, writable) == kAudioUnitErr_InvalidProperty);
    check(writeBypass(echo, 1) != noErr);
};

template <typename P>
OSStatus writeOffline(UnitHost<P>& host, UInt32 value)
{
    return AudioUnitSetProperty(host.unit,
                                kAudioUnitProperty_OfflineRender,
                                kAudioUnitScope_Global,
                                0,
                                &value,
                                sizeof(value));
}

auto tOffline = test("AU/offlineRenderReachesTheBlockAsOffline") = []
{
    auto host = UnitHost<GainPlugin>("Gain");

    auto size = UInt32 {};
    auto writable = Boolean {};
    check(AudioUnitGetPropertyInfo(host.unit,
                                   kAudioUnitProperty_OfflineRender,
                                   kAudioUnitScope_Global,
                                   0,
                                   &size,
                                   &writable)
          == noErr);
    check(size == sizeof(UInt32));
    check(writable);

    check(host.render(maxBlock) == noErr);
    check(!host.plugin().offline);

    check(writeOffline(host, 1) == noErr);

    auto value = UInt32 {7};
    size = sizeof(value);
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_OfflineRender,
                               kAudioUnitScope_Global,
                               0,
                               &value,
                               &size)
          == noErr);
    check(value == 1);

    check(host.render(maxBlock) == noErr);
    check(host.plugin().offline);

    check(writeOffline(host, 0) == noErr);
    check(host.render(maxBlock) == noErr);
    check(!host.plugin().offline);
};

auto tOfflineSpec = test("AU/offlineRenderReachesInitializeAsOffline") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    check(writeOffline(host, 1) == noErr);
    check(host.initialize() == noErr);
    check(host.plugin().spec.isOffline);
    check(host.render(maxBlock) == noErr);
    check(host.plugin().offline);

    check(writeOffline(host, 0) == noErr);
    check(host.initialize() == noErr);
    check(!host.plugin().spec.isOffline);
    check(host.render(maxBlock) == noErr);
    check(!host.plugin().offline);
};

// As JUCE's wrapper: a change while initialized prepares again at once, at the
// rate and slice size Initialize() used, and the next block agrees; the same
// value again prepares nothing.
auto tOfflineAgain = test("AU/offlineRenderWhileInitializedPreparesAgain") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    auto prepares = plugin.prepares;
    auto resets = plugin.resets;
    check(!plugin.spec.isOffline);

    check(writeOffline(host, 1) == noErr);
    check(plugin.prepares == prepares + 1);
    check(plugin.resets == resets + 1);
    check(plugin.spec.isOffline);
    check(plugin.spec.sampleRate == sampleRate);
    check(plugin.spec.maxBlockSize == maxBlock);
    check(host.render(maxBlock) == noErr);
    check(plugin.offline);

    check(writeOffline(host, 1) == noErr);
    check(plugin.prepares == prepares + 1);

    check(writeOffline(host, 0) == noErr);
    check(plugin.prepares == prepares + 2);
    check(!plugin.spec.isOffline);
    check(host.render(maxBlock) == noErr);
    check(!plugin.offline);

    check(writeOffline(host, 0) == noErr);
    check(plugin.prepares == prepares + 2);
};

auto tAUFormat = test("AU/anInstanceSetsTheFormatBeforeTheLayout") = []
{
    setCurrentPluginFormat(PluginFormat::Unknown);

    auto host = UnitHost<GainPlugin>("Gain");
    check(currentPluginFormat() == PluginFormat::AU);
    check(host.plugin().format() == PluginFormat::AU);
};

auto tBypassReads = test("AU/readingBypassFollowsTheParameter") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& bypass = host.plugin().params.bypass;

    check(readBypass(host) == 0);

    bypass.setValue(1.f);
    check(readBypass(host) == 1);

    bypass.setValue(0.f);
    check(readBypass(host) == 0);
};

auto tBypassWrites = test("AU/writingBypassMovesTheParameterAndItsLane") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& bypass = host.plugin().params.bypass;
    auto bypassId = host.hostIdOf(bypass);
    auto log = GestureLog {};
    auto properties = PropertyLog {};
    listenForBypass(host, properties);

    auto listener = AUEventListenerRef {};
    check(AUEventListenerCreate(&recordGesture,
                                &log,
                                CFRunLoopGetCurrent(),
                                kCFRunLoopDefaultMode,
                                0.0,
                                0.0,
                                &listener)
          == noErr);

    auto event = AudioUnitEvent {};
    event.mEventType = kAudioUnitEvent_ParameterValueChange;
    event.mArgument.mParameter = {host.unit, bypassId, kAudioUnitScope_Global, 0};
    check(AUEventListenerAddEventType(listener, &log, &event) == noErr);

    check(writeBypass(host, 1) == noErr);
    check(bypass.isOn());
    check(host.hostValue(bypassId) == 1.f);
    check(readBypass(host) == 1);
    check(properties.bypass == 1);

    check(pumpUntil([&] { return !log.types.empty(); }));
    check(log.types[0] == kAudioUnitEvent_ParameterValueChange);
    check(log.ids[0] == bypassId);
    check(log.values[0] == 1.f);

    check(host.render(maxBlock) == noErr);
    check(bypass.isOn());
    check(host.hostValue(bypassId) == 1.f);

    check(writeBypass(host, 0) == noErr);
    check(!bypass.isOn());
    check(host.hostValue(bypassId) == 0.f);

    AUListenerDispose(listener);
};

auto tBypassPosted = test("AU/aBypassMoveIsPostedToPropertyListeners") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;
    auto log = PropertyLog {};
    listenForBypass(host, log);

    check(host.hostWrites(host.hostIdOf(params.bypass), 1.f) == noErr);
    check(log.bypass == 1);

    check(host.hostWrites(host.hostIdOf(params.bypass), 1.f) == noErr);
    check(host.hostWrites(host.hostIdOf(params.gain), -6.f) == noErr);
    check(log.bypass == 1);

    auto& edits = *host.plugin().hostEditListener();
    auto index = host.plugin().parameters().indexOf(&params.bypass);
    edits.beginParameterEdit(index);
    params.bypass.setValue(0.f);
    edits.performParameterEdit(index, params.bypass.getNormalized());
    edits.endParameterEdit(index);
    check(log.bypass == 2);
    check(readBypass(host) == 0);

    edits.beginParameterEdit(0);
    params.gain.setValue(-3.f);
    edits.performParameterEdit(0, params.gain.getNormalized());
    edits.endParameterEdit(0);
    check(log.bypass == 2);
};

auto tBypassHeld = test("AU/aHeldBypassDropsTheWriteAndMirrorsItBack") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& bypass = host.plugin().params.bypass;
    auto bypassId = host.hostIdOf(bypass);
    auto& edits = *host.plugin().hostEditListener();
    auto index = host.plugin().parameters().indexOf(&bypass);
    check(host.render(maxBlock) == noErr);

    edits.beginParameterEdit(index);
    check(writeBypass(host, 1) == noErr);
    check(!bypass.isOn());
    check(readBypass(host) == 0);

    check(host.render(maxBlock) == noErr);
    check(!bypass.isOn());
    check(host.hostValue(bypassId) == 0.f);

    edits.endParameterEdit(index);

    check(writeBypass(host, 1) == noErr);
    check(bypass.isOn());
};

auto tCocoaView = test("AU/theCocoaViewIsAnsweredOnlyWithAView") = []
{
    auto host = UnitHost<GainPlugin>("Gain");

    auto size = UInt32 {};
    auto writable = Boolean {};
    auto answered = AudioUnitGetPropertyInfo(host.unit,
                                             kAudioUnitProperty_CocoaUI,
                                             kAudioUnitScope_Global,
                                             0,
                                             &size,
                                             &writable)
                    == noErr;

#if MAKEASOUND_AU_HAS_VIEW
    check(answered);
    check(size == sizeof(AudioUnitCocoaViewInfo));

    auto info = AudioUnitCocoaViewInfo {};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_CocoaUI,
                               kAudioUnitScope_Global,
                               0,
                               &info,
                               &size)
          == noErr);

    auto className = CFOwned<CFStringRef>(info.mCocoaAUViewClass[0]);
    auto bundle = CFOwned<CFURLRef>(info.mCocoaAUViewBundleLocation);
    check(bundle.value != nullptr);

    auto* factoryClass = objc_getClass(toUtf8(className.value).c_str());
    check(factoryClass != nullptr);

    auto* protocol = objc_getProtocol("AUCocoaUIBase");
    check(protocol != nullptr && class_conformsToProtocol(factoryClass, protocol));
#else
    check(!answered);
#endif

    auto* adapter = static_cast<void*>(nullptr);
    size = sizeof(adapter);
    check(AudioUnitGetProperty(host.unit,
                               AU::adapterProperty,
                               kAudioUnitScope_Global,
                               0,
                               &adapter,
                               &size)
          == noErr);
    check(adapter != nullptr);
};

void pumpFor(int milliseconds)
{
    eacp::Threads::runEventLoopUntil([] { return false; },
                                     eacp::Time::MS {milliseconds});
}

// An event listener on the run loop for every value change of `ids`.
template <typename P>
AUEventListenerRef listenForValues(UnitHost<P>& host,
                                   GestureLog& log,
                                   const std::vector<AudioUnitParameterID>& ids)
{
    auto listener = AUEventListenerRef {};
    check(AUEventListenerCreate(&recordGesture,
                                &log,
                                CFRunLoopGetCurrent(),
                                kCFRunLoopDefaultMode,
                                0.0,
                                0.0,
                                &listener)
          == noErr);

    for (auto id: ids)
    {
        auto event = AudioUnitEvent {};
        event.mEventType = kAudioUnitEvent_ParameterValueChange;
        event.mArgument.mParameter = {host.unit, id, kAudioUnitScope_Global, 0};
        check(AUEventListenerAddEventType(listener, &log, &event) == noErr);
    }

    return listener;
}

auto tContextName = test("AU/theContextNameReachesTheTrackInfo") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    check(!plugin.trackInfo().isValid);

    auto setName = [&](const char* text)
    {
        auto name = CFStringCreateWithCString(nullptr, text, kCFStringEncodingUTF8);
        auto status = AudioUnitSetProperty(host.unit,
                                           kAudioUnitProperty_ContextName,
                                           kAudioUnitScope_Global,
                                           0,
                                           &name,
                                           sizeof(name));
        CFRelease(name);
        return status;
    };

    check(setName("Lead Vocal") == noErr);
    check(plugin.trackInfoChanges == 1);
    check(plugin.trackInfo().isValid);
    check(plugin.trackInfo().name == "Lead Vocal");

    check(setName("Drums") == noErr);
    check(plugin.trackInfoChanges == 2);
    check(plugin.trackInfo().name == "Drums");

    // The base still answers the property with what the host set.
    auto read = CFStringRef {};
    auto size = UInt32 {sizeof(read)};
    check(AudioUnitGetProperty(host.unit,
                               kAudioUnitProperty_ContextName,
                               kAudioUnitScope_Global,
                               0,
                               &read,
                               &size)
          == noErr);
    check(AU::toUtf8(read) == "Drums");
    CFRelease(read);
};

auto tPluginMovePosted = test("AU/aPluginSideMoveReachesAnEventListener") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto gainId = host.hostIdOf(gain);
    auto log = GestureLog {};
    auto listener = listenForValues(host, log, {gainId});

    // The render finds the move and raises a bit; the timer posts it.
    gain.setValue(-7.f);
    check(host.render(maxBlock) == noErr);
    check(pumpUntil([&] { return !log.types.empty(); }));
    check(log.types.size() == 1);
    check(log.ids[0] == gainId);
    check(near(log.values[0], -7.f));

    // Once: a further render with nothing moved posts nothing.
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.size() == 1);

    // A host write is the host's own news.
    check(host.hostWrites(gainId, -2.f) == noErr);
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.size() == 1);

    AUListenerDispose(listener);
};

// Under IdScheme::TamberPlug a value the plugin moves on its own is mirrored
// into the unit's values, which a host reads, but posts no event a DAW would
// record (PluginMoveReports::GesturesOnly), as Plug's AU did; a bulk
// notification and a gesture still post.
auto tPlugMoveMirrored =
    test("AU/aTamberPlugPortMirrorsAPluginSideMoveWithoutAnEvent") = []
{
    auto host = UnitHost<GainPlugin>(plugPortComponentFor("Pgan"));
    auto& gain = host.plugin().params.gain;
    auto gainId = host.hostIdOf(gain);
    auto log = GestureLog {};
    auto listener = listenForValues(host, log, {gainId});

    gain.setValue(-7.f);
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.empty());
    check(near(host.hostValue(gainId), -7.f));

    // What the host was never told.
    host.plugin().notifyHostParameterValuesChanged();
    check(pumpUntil([&] { return !log.types.empty(); }));
    check(log.types.size() == 1);
    check(near(log.values[0], -7.f));

    auto& edits = *host.plugin().hostEditListener();
    edits.beginParameterEdit(0);
    gain.setValue(-12.f);
    edits.performParameterEdit(0, gain.getNormalized());
    edits.endParameterEdit(0);
    check(pumpUntil([&] { return log.types.size() == 2; }));
    check(near(log.values[1], -12.f));

    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.size() == 2);

    AUListenerDispose(listener);
};

// A parameter's own reportsPluginMoves, or its group's, overrides the scheme's
// either way; every value is mirrored all the same.
void checkMoveReports(AudioComponent component, bool native)
{
    auto host = UnitHost<MoveReportPlugin>(component);
    auto& p = host.plugin().params;
    auto all = std::vector<FloatParam*> {
        &p.plain, &p.reported, &p.unreported, &p.quiet.muted, &p.quiet.loud};
    auto ids = std::vector<AudioUnitParameterID> {};

    for (auto* param: all)
        ids.push_back(host.hostIdOf(*param));

    auto log = GestureLog {};
    auto listener = listenForValues(host, log, ids);

    for (auto* param: all)
        param->setValue(0.5f);

    check(host.render(maxBlock) == noErr);
    check(pumpUntil([&] { return log.types.size() >= (native ? 3u : 2u); }));
    pumpFor(150);

    auto posted = [&](const FloatParam& param)
    { return std::ranges::count(log.ids, host.hostIdOf(param)) == 1; };

    check(log.types.size() == (native ? 3u : 2u));
    check(posted(p.plain) == native);
    check(posted(p.reported));
    check(!posted(p.unreported));
    check(!posted(p.quiet.muted));
    check(posted(p.quiet.loud));

    for (auto id: ids)
        check(near(host.hostValue(id), 0.5f));

    AUListenerDispose(listener);
}

auto tMoveReportChoices =
    test("AU/aParametersMoveReportChoiceOverridesTheSchemes") = []
{
    checkMoveReports(plugPortComponentFor("Nmov"), true);
    checkMoveReports(plugPortComponentFor("Pmov"), false);
};

auto tHeldMoveNotPosted = test("AU/aHeldParameterIsLeftToItsGesture") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto gainId = host.hostIdOf(gain);
    auto log = GestureLog {};
    auto listener = listenForValues(host, log, {gainId});
    auto& edits = *host.plugin().hostEditListener();

    edits.beginParameterEdit(0);
    gain.setValue(-18.f);
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.empty());
    check(near(host.hostValue(gainId), -18.f));

    edits.performParameterEdit(0, gain.getNormalized());
    edits.endParameterEdit(0);
    check(pumpUntil([&] { return !log.types.empty(); }));
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.size() == 1);

    AUListenerDispose(listener);
};

auto tBulkPosted = test("AU/manyValuesChangedPostsAnEventPerParameter") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;
    const auto& list = host.plugin().parameters();
    auto ids = std::vector<AudioUnitParameterID> {};

    for (auto i = 0; i < list.size(); ++i)
        if (list.isHostExposed(i))
            ids.push_back(list.entry(i).hostId);

    auto log = GestureLog {};
    auto listener = listenForValues(host, log, ids);
    auto properties = PropertyLog {};
    listenForBypass(host, properties);

    moveEveryParameter(params);
    host.plugin().notifyHostParameterValuesChanged();

    // Globals() holds them at once, before any render.
    check(near(host.hostValue(host.hostIdOf(params.gain)), -12.f));
    check(near(host.hostValue(host.hostIdOf(params.mode)), 2.f));
    check(properties.bypass == 1);

    check(pumpUntil([&] { return log.types.size() >= ids.size(); }));
    check(
        std::all_of(log.ids.begin(),
                    log.ids.end(),
                    [&](auto id)
                    { return std::find(ids.begin(), ids.end(), id) != ids.end(); }));

    // The next render takes them as the host's and posts nothing more.
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.size() == ids.size());
    check(near(params.gain.getValue(), -12.f));

    AUListenerDispose(listener);
};

template <typename P>
std::vector<AudioUnitParameterID> listedIds(UnitHost<P>& host)
{
    const auto& list = host.plugin().parameters();
    auto ids = std::vector<AudioUnitParameterID> {};

    for (auto i = 0; i < list.size(); ++i)
        if (list.isHostExposed(i))
            ids.push_back(list.entry(i).hostId);

    return ids;
}

// The last value the log holds for `id`, as a host caching event values has it.
std::optional<float> lastValueOf(const GestureLog& log, AudioUnitParameterID id)
{
    auto value = std::optional<float> {};

    for (auto i = 0; i < log.ids.size(); ++i)
        if (log.ids[i] == id && log.types[i] == kAudioUnitEvent_ParameterValueChange)
            value = log.values[i];

    return value;
}

// JUCE's AU hosting restores ClassInfo from its own thread, reads
// the values back, and keeps whatever value events land later: those must carry
// the restored values, posted for each parameter the restore changed.
auto tRestorePosted =
    test("AU/aRestoreOffTheMessageThreadPostsTheRestoredValues") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    auto target = UnitHost<GainPlugin>("Gain");
    const auto& params = target.plugin().params;
    auto gainId = target.hostIdOf(params.gain);
    auto modeId = target.hostIdOf(params.mode);
    auto ids = listedIds(target);
    auto log = GestureLog {};
    auto listener = listenForValues(target, log, ids);

    check(target.hostWrites(gainId, -7.f) == noErr);

    auto status = OSStatus {-1};
    eacp::Threads::Thread([&] { status = restoreClassInfo(target, info.value); })
        .join();
    check(status == noErr);
    check(near(target.hostValue(gainId), -12.f));

    check(pumpUntil(
        [&] { return lastValueOf(log, gainId) && lastValueOf(log, modeId); }));
    pumpFor(150);

    check(near(*lastValueOf(log, gainId), -12.f));
    check(near(*lastValueOf(log, modeId), 2.f));

    for (auto id: ids)
        if (auto value = lastValueOf(log, id))
            check(near(*value, target.hostValue(id)));

    AUListenerDispose(listener);
};

// A plugin reports a load the host made off the message thread once the rest of
// it has run there, by when the host may have written a newer value and restored
// again: an event for the value the host wrote, posted then and landing after the
// host read the restored one back, would undo the restore in the host's view.
auto tNoStaleValues =
    test("AU/aValuesChangedReportPostsNoValueTheHostAlreadyHas") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;
    auto gainId = host.hostIdOf(params.gain);
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(host));
    auto log = GestureLog {};
    auto listener = listenForValues(host, log, listedIds(host));

    check(host.hostWrites(gainId, -7.f) == noErr);
    host.plugin().notifyHostParameterValuesChanged();

    check(restoreClassInfo(host, info.value) == noErr);
    check(near(host.hostValue(gainId), 0.f));

    pumpFor(150);
    check(lastValueOf(log, gainId).has_value());
    check(near(*lastValueOf(log, gainId), 0.f));

    // Nothing the plugin moved, so nothing is posted.
    log = GestureLog {};
    host.plugin().notifyHostParameterValuesChanged();
    pumpFor(150);
    check(log.types.empty());

    AUListenerDispose(listener);
};

auto tClassInfoPosted = test("AU/markChangedPostsClassInfo") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto log = PropertyLog {};
    check(AudioUnitAddPropertyListener(
              host.unit, kAudioUnitProperty_ClassInfo, &recordProperty, &log)
          == noErr);

    host.plugin().state.preset = "Edited";
    host.plugin().state.markChanged();
    check(log.classInfo == 1);

    // A restore is the host's own doing.
    auto source = UnitHost<GainPlugin>("Gain");
    source.plugin().state.preset = "Other";
    source.plugin().state.markChanged();
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    check(restoreClassInfo(host, info.value) == noErr);
    check(pumpUntil([&] { return host.plugin().state.preset == "Other"; }));
    check(log.classInfo == 1);
};

// ClassInfo with its `version` replaced, as an AUAudioUnit's own state has it.
CFOwned<CFPropertyListRef> withVersion(CFPropertyListRef info, SInt32 version)
{
    auto* copy = CFDictionaryCreateMutableCopy(
        kCFAllocatorDefault, 0, static_cast<CFDictionaryRef>(info));
    auto number =
        CFOwned<CFNumberRef>(CFNumberCreate(nullptr, kCFNumberSInt32Type, &version));
    CFDictionarySetValue(copy, CFSTR("version"), number.value);
    return CFOwned<CFPropertyListRef>(copy);
}

auto tVersionOne = test("AU/classInfoOfVersionOneRestoresAsZero") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    auto info = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    auto one = withVersion(info.value, 1);
    auto target = UnitHost<GainPlugin>("Gain");
    check(restoreClassInfo(target, one.value) == noErr);
    check(near(target.plugin().params.gain.getValue(), -12.f));
    check(target.plugin().params.mode.getIndex() == 2);

    // The caller's dictionary is left as it was.
    auto* version = static_cast<CFNumberRef>(CFDictionaryGetValue(
        static_cast<CFDictionaryRef>(one.value), CFSTR("version")));
    auto value = SInt32 {};
    CFNumberGetValue(version, kCFNumberSInt32Type, &value);
    check(value == 1);

    auto two = withVersion(info.value, 2);
    auto other = UnitHost<GainPlugin>("Gain");
    check(restoreClassInfo(other, two.value) == kAudioUnitErr_InvalidPropertyValue);
    check(near(other.plugin().params.gain.getValue(), 0.f));
};

// A JUCE build's session, as its AU wrapper saves one.

using JuceFixtures::FixturePlugin;

// The id a JUCE build gave `cutoff`, which is not this build's.
const auto juceCutoffId = Compat::juceStringHash("cutoff") & 0x7fffffffu;

void appendBigEndian(CFMutableDataRef data, UInt32 value)
{
    auto big = CFSwapInt32HostToBig(value);
    CFDataAppendBytes(data, reinterpret_cast<const UInt8*>(&big), sizeof(big));
}

// The SDK's keys of `ours` (a unit under the same codes), the JUCE build's
// parameter data (one global parameter under its own id) and its plugin state
// under jucePluginState, as JUCE's SaveState writes them.
CFOwned<CFPropertyListRef>
    juceClassInfo(CFPropertyListRef ours, std::string_view state, SInt32 version = 0)
{
    auto* copy = CFDictionaryCreateMutableCopy(
        kCFAllocatorDefault, 0, static_cast<CFDictionaryRef>(ours));
    CFDictionaryRemoveValue(copy, CFSTR("MakeASoundState"));

    auto data =
        CFOwned<CFMutableDataRef>(CFDataCreateMutable(kCFAllocatorDefault, 0));
    appendBigEndian(data.value, kAudioUnitScope_Global);
    appendBigEndian(data.value, 0);
    appendBigEndian(data.value, 1);
    appendBigEndian(data.value, juceCutoffId);
    appendBigEndian(data.value, std::bit_cast<UInt32>(440.f));
    CFDictionarySetValue(copy, CFSTR("data"), data.value);

    auto juceState =
        CFOwned<CFDataRef>(CFDataCreate(kCFAllocatorDefault,
                                        reinterpret_cast<const UInt8*>(state.data()),
                                        static_cast<CFIndex>(state.size())));
    CFDictionarySetValue(copy, CFSTR("jucePluginState"), juceState.value);

    auto number =
        CFOwned<CFNumberRef>(CFNumberCreate(nullptr, kCFNumberSInt32Type, &version));
    CFDictionarySetValue(copy, CFSTR("version"), number.value);

    return CFOwned<CFPropertyListRef>(copy);
}

bool hasGlobalParameter(AudioUnit unit, AudioUnitParameterID id)
{
    auto value = AudioUnitParameterValue {};
    return AudioUnitGetParameter(unit, id, kAudioUnitScope_Global, 0, &value)
           == noErr;
}

auto tJuceState = test("AU/aJuceClassInfoLoadsThroughThePluginsReader") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = juceClassInfo(ours.value, JuceFixtures::blob());

    auto target = UnitHost<FixturePlugin>("Gain");
    check(restoreClassInfo(target, info.value) == noErr);

    auto& plugin = target.plugin();
    check(plugin.legacyLoads == 1);
    check(plugin.origin == ForeignOrigin::JuceAU);
    check(plugin.context == StateContext::Session);
    check(JuceFixtures::holdsFixtureValues(plugin.params));
    // The skewed cutoff's host value is its normalized one.
    check(near(target.hostValue(target.hostIdOf(plugin.params.cutoff)),
               JuceFixtures::cutoffRange.toNormalized(440.f),
               1e-5));

    // The JUCE build's ids never reached Globals(), which must not grow.
    check(!hasGlobalParameter(target.unit, juceCutoffId));

    // The next save is the native document, and it loads as one.
    auto saved = CFOwned<CFPropertyListRef>(copyClassInfo(target));
    auto* dictionary = static_cast<CFDictionaryRef>(saved.value);
    check(CFDictionaryGetValue(dictionary, CFSTR("MakeASoundState")) != nullptr);
    check(CFDictionaryGetValue(dictionary, CFSTR("jucePluginState")) == nullptr);

    auto again = UnitHost<FixturePlugin>("Gain");
    check(restoreClassInfo(again, saved.value) == noErr);
    check(again.plugin().legacyLoads == 0);
    check(JuceFixtures::holdsFixtureValues(again.plugin().params));
};

auto tJuceStateForms =
    test("AU/aJuceClassInfoLoadsFromADocumentAndAtVersionOne") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    // A JUCE AUv3's own state, version 1.
    auto one = juceClassInfo(ours.value, JuceFixtures::blob(), 1);
    auto target = UnitHost<FixturePlugin>("Gain");
    check(restoreClassInfo(target, one.value) == noErr);
    check(JuceFixtures::holdsFixtureValues(target.plugin().params));
    check(!hasGlobalParameter(target.unit, juceCutoffId));

    auto info = juceClassInfo(ours.value, JuceFixtures::blob());
    auto document = UnitHost<FixturePlugin>("Gain");
    check(AudioUnitSetProperty(document.unit,
                               kAudioUnitProperty_ClassInfoFromDocument,
                               kAudioUnitScope_Global,
                               0,
                               &info.value,
                               sizeof(info.value))
          == noErr);
    check(document.plugin().origin == ForeignOrigin::JuceAU);
    check(JuceFixtures::holdsFixtureValues(document.plugin().params));
    check(!hasGlobalParameter(document.unit, juceCutoffId));
};

auto tJuceRefused = test("AU/aJuceClassInfoThePluginRefusesMovesNothing") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = juceClassInfo(ours.value, JuceFixtures::blob());

    auto target = UnitHost<FixturePlugin>("Gain");
    target.plugin().refuse = true;
    check(restoreClassInfo(target, info.value) == noErr);
    check(target.plugin().legacyLoads == 1);
    check(JuceFixtures::holdsDefaults(target.plugin().params));
    check(near(target.hostValue(target.hostIdOf(target.plugin().params.cutoff)),
               JuceFixtures::cutoffRange.toNormalized(1000.f),
               1e-5));
    check(!hasGlobalParameter(target.unit, juceCutoffId));

    // Another component's codes are refused before the plugin hears of it.
    auto echo = UnitHost<SynthPlugin>("Echo");
    echo.plugin().params.level.setValue(0.8f);
    check(restoreClassInfo(echo, info.value) != noErr);
    check(near(echo.plugin().params.level.getValue(), 0.8f));
};

auto tJuceOffThread =
    test("AU/aJuceClassInfoFromAWorkerLoadsOnTheMessageThread") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = juceClassInfo(ours.value, JuceFixtures::blob());

    auto target = UnitHost<FixturePlugin>("Gain");
    auto result = OSStatus {-1};
    auto loader = eacp::Threads::Thread(
        [&] { result = restoreClassInfo(target, info.value); });
    loader.join();

    check(result == noErr);
    check(target.plugin().legacyLoads == 0);
    check(pumpUntil([&] { return target.plugin().legacyLoads == 1; }));
    check(JuceFixtures::holdsFixtureValues(target.plugin().params));

    // Its parameterValuesChanged mirrored the values into Globals().
    check(near(target.hostValue(target.hostIdOf(target.plugin().params.cutoff)),
               JuceFixtures::cutoffRange.toNormalized(440.f),
               1e-5));
    check(!hasGlobalParameter(target.unit, juceCutoffId));
};

// A Tamber Plug build's session, as its AU wrapper saved one.

using TamberPlugFixtures::ChorusPort;
using TamberPlugFixtures::SVFPort;

// A Plug fixture's dictionary under the codes of `ours` (a unit hosting the port
// under the test module's codes); every other key as Plug wrote it.
CFOwned<CFPropertyListRef> plugClassInfo(CFPropertyListRef ours,
                                         std::string_view fixture)
{
    auto xml = CFOwned<CFDataRef>(
        CFDataCreate(kCFAllocatorDefault,
                     reinterpret_cast<const UInt8*>(fixture.data()),
                     static_cast<CFIndex>(fixture.size())));
    auto parsed = CFOwned<CFPropertyListRef>(CFPropertyListCreateWithData(
        kCFAllocatorDefault, xml.value, kCFPropertyListImmutable, nullptr, nullptr));
    check(parsed.value != nullptr);

    auto* copy = CFDictionaryCreateMutableCopy(
        kCFAllocatorDefault, 0, static_cast<CFDictionaryRef>(parsed.value));

    for (auto* key: {CFSTR("type"), CFSTR("subtype"), CFSTR("manufacturer")})
        CFDictionarySetValue(
            copy,
            key,
            CFDictionaryGetValue(static_cast<CFDictionaryRef>(ours), key));

    return CFOwned<CFPropertyListRef>(copy);
}

std::string dataUnder(CFPropertyListRef info, CFStringRef key)
{
    auto* data = static_cast<CFDataRef>(
        CFDictionaryGetValue(static_cast<CFDictionaryRef>(info), key));

    if (data == nullptr)
        return {};

    return {reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
            static_cast<size_t>(CFDataGetLength(data))};
}

// None of Plug's ids, its list indices, reached Globals().
template <typename P>
bool holdsNoPlugIds(UnitHost<P>& host, int count)
{
    const auto& list = host.plugin().parameters();

    for (auto id = 0; id < count; ++id)
    {
        auto ours = false;

        for (auto i = 0; i < list.size(); ++i)
            ours = ours || list.entry(i).hostId == static_cast<uint32_t>(id);

        if (!ours && hasGlobalParameter(host.unit, static_cast<UInt32>(id)))
            return false;
    }

    return true;
}

auto tPlugFixture = test("AU/thePlugFixturesHoldPlugsDocuments") = []
{
    auto standIn = ScopedStandIn<SVFPort>(Module::gainStandIn);
    auto source = UnitHost<SVFPort>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));

    auto svf = plugClassInfo(ours.value, TamberPlugFixtures::svfClassInfo);
    check(dataUnder(svf.value, CFSTR("TamberPlugState"))
          == TamberPlugFixtures::svfDocument);

    auto chorus = plugClassInfo(ours.value, TamberPlugFixtures::chorusClassInfo);
    check(dataUnder(chorus.value, CFSTR("TamberPlugState"))
          == TamberPlugFixtures::chorusDocument);
};

auto tPlugState = test("AU/aTamberPlugClassInfoLoadsThroughThePluginsReader") = []
{
    auto standIn = ScopedStandIn<SVFPort>(Module::gainStandIn);
    auto source = UnitHost<SVFPort>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = plugClassInfo(ours.value, TamberPlugFixtures::svfClassInfo);

    auto target = UnitHost<SVFPort>("Gain");
    check(restoreClassInfo(target, info.value) == noErr);

    auto& plugin = target.plugin();
    check(plugin.legacyLoads == 1);
    check(plugin.origin == ForeignOrigin::TamberPlugAU);
    check(plugin.context == StateContext::Session);
    check(TamberPlugFixtures::holdsSVFValues(plugin.params));
    check(near(target.hostValue(target.hostIdOf(plugin.params.highPass.cutoff)),
               0.4f));
    check(target.hostValue(target.hostIdOf(plugin.params.lowPass.enabled)) == 0.f);

    // Plug's `data`, under its own ids, never reached Globals().
    check(holdsNoPlugIds(target, TamberPlugFixtures::svfParameterCount));

    // The next save is the native document, and it loads as one.
    auto saved = CFOwned<CFPropertyListRef>(copyClassInfo(target));
    auto* dictionary = static_cast<CFDictionaryRef>(saved.value);
    check(CFDictionaryGetValue(dictionary, CFSTR("MakeASoundState")) != nullptr);
    check(CFDictionaryGetValue(dictionary, CFSTR("TamberPlugState")) == nullptr);

    auto again = UnitHost<SVFPort>("Gain");
    check(restoreClassInfo(again, saved.value) == noErr);
    check(again.plugin().legacyLoads == 0);
    check(TamberPlugFixtures::holdsSVFValues(again.plugin().params));
};

auto tPlugChoices = test("AU/aTamberPlugClassInfoLoadsChoicesByName") = []
{
    auto standIn = ScopedStandIn<ChorusPort>(Module::gainStandIn);
    auto source = UnitHost<ChorusPort>("Gain");
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = plugClassInfo(ours.value, TamberPlugFixtures::chorusClassInfo);

    auto target = UnitHost<ChorusPort>("Gain");
    check(restoreClassInfo(target, info.value) == noErr);
    check(target.plugin().legacyLoads == 1);
    check(TamberPlugFixtures::holdsChorusValues(target.plugin().params));
    check(target.hostValue(target.hostIdOf(target.plugin().params.mode)) == 1.f);
    check(holdsNoPlugIds(target, TamberPlugFixtures::chorusParameterCount));

    // The document form, as Logic restores it.
    auto document = UnitHost<ChorusPort>("Gain");
    check(AudioUnitSetProperty(document.unit,
                               kAudioUnitProperty_ClassInfoFromDocument,
                               kAudioUnitScope_Global,
                               0,
                               &info.value,
                               sizeof(info.value))
          == noErr);
    check(document.plugin().origin == ForeignOrigin::TamberPlugAU);
    check(TamberPlugFixtures::holdsChorusValues(document.plugin().params));
};

auto tPlugRefused = test("AU/aTamberPlugClassInfoThePluginRefusesMovesNothing") = []
{
    auto info = CFOwned<CFPropertyListRef> {};

    {
        auto standIn = ScopedStandIn<SVFPort>(Module::gainStandIn);
        auto source = UnitHost<SVFPort>("Gain");
        auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
        auto made = plugClassInfo(ours.value, TamberPlugFixtures::svfClassInfo);
        std::swap(info.value, made.value);

        auto target = UnitHost<SVFPort>("Gain");
        target.plugin().refuse = true;
        check(restoreClassInfo(target, info.value) == noErr);
        check(target.plugin().legacyLoads == 1);
        check(TamberPlugFixtures::holdsSVFDefaults(target.plugin().params));
        check(holdsNoPlugIds(target, TamberPlugFixtures::svfParameterCount));
    }

    // A plugin that never opted in (loadLegacy's default) keeps its values.
    auto unported = UnitHost<GainPlugin>("Gain");
    unported.plugin().params.gain.setValue(-3.f);
    check(restoreClassInfo(unported, info.value) == noErr);
    check(near(unported.plugin().params.gain.getValue(), -3.f));
};

// An effect with no bypass parameter answers BypassEffect through the one the
// wrapper adds, and the host's bypass reaches the audio.
auto tAddedBypass = test("AU/theWrappersBypassAnswersBypassEffect") = []
{
    auto standIn = ScopedStandIn<UnbypassedGainPlugin>(Module::gainStandIn);
    auto host = UnitHost<UnbypassedGainPlugin>("Gain");
    const auto& list = host.plugin().parameters();
    auto bypassId = list.entry(list.bypassIndex()).hostId;
    auto size = UInt32 {};
    auto writable = Boolean {};

    check(bypassId == MakeASound::hostIdFor("__bypass"));
    check(bypassInfo(host, size, writable) == noErr);
    check(writable);
    check(readBypass(host) == 0);

    host.plugin().params.gain.setValue(6.f);
    host.inputs[0].fill(0.5f);

    check(writeBypass(host, 1) == noErr);
    check(readBypass(host) == 1);
    check(host.hostValue(bypassId) == 1.f);

    // Past the 480-sample crossfade.
    for (auto b = 0; b < 10; ++b)
        check(host.render(blockSize) == noErr);

    check(host.renderedSample(0, 0) == 0.5f);
    check(host.renderedSample(1, blockSize - 1) == 0.5f);
};

// A JUCE port under its JUCE build's ids (JucePort.h), through the factory the
// test module builds over a description of its own.

using JucePort::PortPlugin;

struct PublishedInfo
{
    OSStatus status = noErr;
    AudioUnitParameterInfo info {};
    std::string name;
};

PublishedInfo publishedInfo(AudioUnit unit, AudioUnitParameterID id)
{
    auto result = PublishedInfo {};
    auto size = UInt32 {sizeof(result.info)};
    result.status = AudioUnitGetProperty(unit,
                                         kAudioUnitProperty_ParameterInfo,
                                         kAudioUnitScope_Global,
                                         id,
                                         &result.info,
                                         &size);

    if (result.status == noErr)
    {
        result.name = toUtf8(result.info.cfNameString);

        if ((result.info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0)
            CFRelease(result.info.cfNameString);
    }

    return result;
}

std::vector<std::string>
    valueStringsOf(AudioUnit unit, AudioUnitParameterID id, OSStatus& result)
{
    auto strings = CFArrayRef {};
    auto size = UInt32 {sizeof(strings)};
    result = AudioUnitGetProperty(unit,
                                  kAudioUnitProperty_ParameterValueStrings,
                                  kAudioUnitScope_Global,
                                  id,
                                  &strings,
                                  &size);

    auto names = std::vector<std::string> {};

    if (result != noErr || strings == nullptr)
        return names;

    for (auto i = CFIndex {0}; i < CFArrayGetCount(strings); ++i)
        names.push_back(
            toUtf8(static_cast<CFStringRef>(CFArrayGetValueAtIndex(strings, i))));

    CFRelease(strings);
    return names;
}

std::string textForHostValue(AudioUnit unit, AudioUnitParameterID id, float value)
{
    auto request = AudioUnitParameterStringFromValue {};
    request.inParamID = id;
    request.inValue = &value;
    auto size = UInt32 {sizeof(request)};
    check(AudioUnitGetProperty(unit,
                               kAudioUnitProperty_ParameterStringFromValue,
                               kAudioUnitScope_Global,
                               0,
                               &request,
                               &size)
          == noErr);

    auto text = CFOwned<CFStringRef>(request.outString);
    return toUtf8(text.value);
}

float hostValueForText(AudioUnit unit, AudioUnitParameterID id, CFStringRef text)
{
    auto request = AudioUnitParameterValueFromString {};
    request.inParamID = id;
    request.inString = text;
    auto size = UInt32 {sizeof(request)};
    check(AudioUnitGetProperty(unit,
                               kAudioUnitProperty_ParameterValueFromString,
                               kAudioUnitScope_Global,
                               0,
                               &request,
                               &size)
          == noErr);
    return request.outValue;
}

auto tPortType = test("AU/aJucePortRegistersAndDispatchesItsAUType") = []
{
    // The description's auType wins over the category and the layout, in the
    // component info both plists are written from.
    check(portDescriptionFor(IdScheme::JUCE).componentType
          == kAudioUnitType_MusicEffect);
    check(portDescriptionFor(IdScheme::JUCELegacyIndex).componentType
          == kAudioUnitType_Effect);

    // The factory answers that type alone.
    auto other = portDescriptionFor(IdScheme::JUCE);
    other.componentType = kAudioUnitType_Effect;
    check(MakeASoundAUTestPortFactory(&other) == nullptr);

    for (auto scheme: {IdScheme::JUCE, IdScheme::JUCELegacyIndex})
    {
        auto unit = AudioComponentInstance {};
        Module::lastCreated = nullptr;
        check(AudioComponentInstanceNew(portComponentFor(scheme), &unit) == noErr);
        check(Module::lastCreated != nullptr);
        check(Module::lastCreated->name() == "Port");
        check(Module::lastCreated->parameters().identity()
              == policyFor(scheme, {}).parameters);
        AudioComponentInstanceDispose(unit);
    }
};

auto tPortIds = test("AU/aJucePortsParameterIdsAndListAreJuces") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    const auto& p = host.plugin().params;
    const auto& list = host.plugin().parameters();

    check(host.hostIdOf(p.cutoff) == 798419949u);
    check(host.hostIdOf(p.mode) == 3357091u);
    check(host.hostIdOf(p.enabled) == 537889601u);
    check(host.hostIdOf(p.voices) == 1336493441u);
    check(host.hostIdOf(p.env.attack) == 740224584u);

    // JUCE's (hint, id) order over every parameter, the non-automatable one
    // included; the added bypass is in no list.
    auto expected = std::vector<AudioUnitParameterID> {3357091u,
                                                       537889601u,
                                                       740224584u,
                                                       798419949u,
                                                       1336493441u,
                                                       host.hostIdOf(p.quality)};
    check(parameterListOf(host.unit) == expected);

    auto bypass = list.bypassIndex();
    check(bypass >= 0 && list.entry(bypass).addedBypass);
    check(list.entry(bypass).hostId == juceVst3BypassId);
    check(publishedInfo(host.unit, juceVst3BypassId).status
          == kAudioUnitErr_InvalidParameter);
    check(host.hostWrites(juceVst3BypassId, 1.f) == kAudioUnitErr_InvalidParameter);
    check(!hasGlobalParameter(host.unit, juceVst3BypassId));
};

auto tPortRanges = test("AU/aJucePortPublishesJucesRanges") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    const auto& p = host.plugin().params;

    auto always = kAudioUnitParameterFlag_IsReadable
                  | kAudioUnitParameterFlag_IsWritable
                  | kAudioUnitParameterFlag_HasCFNameString
                  | kAudioUnitParameterFlag_ValuesHaveStrings
                  | kAudioUnitParameterFlag_IsHighResolution;

    // Continuous, skew and all: 0..1, the normalized default.
    auto cutoff = publishedInfo(host.unit, host.hostIdOf(p.cutoff));
    check(cutoff.status == noErr && cutoff.name == "Cutoff");
    check(cutoff.info.minValue == 0.f && cutoff.info.maxValue == 1.f);
    check(near(cutoff.info.defaultValue, 0.404752135, 1e-6));
    check(cutoff.info.unit == kAudioUnitParameterUnit_Generic);
    check((cutoff.info.flags & always) == always);
    check((cutoff.info.flags & kAudioUnitParameterFlag_CanRamp) != 0);
    check((cutoff.info.flags & kAudioUnitParameterFlag_NonRealTime) == 0);
    check((cutoff.info.flags & kAudioUnitParameterFlag_DisplayMask) == 0);
    check(near(host.hostValue(host.hostIdOf(p.cutoff)), 0.404752135, 1e-6));

    // An int is continuous to JUCE.
    auto voices = publishedInfo(host.unit, host.hostIdOf(p.voices));
    check(voices.info.minValue == 0.f && voices.info.maxValue == 1.f);
    check(near(voices.info.defaultValue, 0.466666669, 1e-6));
    check(voices.info.unit == kAudioUnitParameterUnit_Generic);

    // A choice of three: 0..2 at 1, Indexed, its names.
    auto mode = publishedInfo(host.unit, host.hostIdOf(p.mode));
    check(mode.info.minValue == 0.f && mode.info.maxValue == 2.f);
    check(mode.info.defaultValue == 1.f);
    check(mode.info.unit == kAudioUnitParameterUnit_Indexed);
    check((mode.info.flags & kAudioUnitParameterFlag_CanRamp) == 0);
    check(host.hostValue(host.hostIdOf(p.mode)) == 1.f);

    auto result = OSStatus {};
    check(valueStringsOf(host.unit, host.hostIdOf(p.mode), result)
          == std::vector<std::string> {"Clean", "Warm", "Hot"});
    check(result == noErr);

    // A bool: 0..1, Boolean.
    auto enabled = publishedInfo(host.unit, host.hostIdOf(p.enabled));
    check(enabled.info.maxValue == 1.f && enabled.info.defaultValue == 1.f);
    check(enabled.info.unit == kAudioUnitParameterUnit_Boolean);
    check(valueStringsOf(host.unit, host.hostIdOf(p.enabled), result).size() == 2);

    // Not automatable: listed all the same, NonRealTime.
    auto quality = publishedInfo(host.unit, host.hostIdOf(p.quality));
    check(quality.status == noErr);
    check((quality.info.flags & kAudioUnitParameterFlag_NonRealTime) != 0);

    // A continuous one has no strings to list.
    valueStringsOf(host.unit, host.hostIdOf(p.cutoff), result);
    check(result != noErr);
};

auto tPortValues =
    test("AU/aJucePortsValuesAreTheNormalizedOnesTimesTheMaximum") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    auto& p = host.plugin().params;
    auto cutoffId = host.hostIdOf(p.cutoff);
    auto modeId = host.hostIdOf(p.mode);
    auto voicesId = host.hostIdOf(p.voices);
    auto qualityId = host.hostIdOf(p.quality);

    check(host.hostWrites(cutoffId, 0.5f) == noErr);
    check(host.hostWrites(modeId, 2.f) == noErr);
    check(host.hostWrites(qualityId, 0.25f) == noErr);
    check(host.render(maxBlock) == noErr);

    check(near(p.cutoff.getValue(), p.cutoff.toPlain(0.5f), 1e-2));
    check(p.mode.getIndex() == 2);
    check(near(p.quality.getValue(), 0.25f));
    check(host.hostValue(cutoffId) == 0.5f);

    // A value the plugin moves reaches Globals() in the same space.
    p.voices.setValue(16.f);
    check(host.render(maxBlock) == noErr);
    check(host.hostValue(voicesId) == 1.f);

    // Text: of the normalized value, and back.
    check(textForHostValue(host.unit, modeId, 0.f) == "Clean");
    check(textForHostValue(host.unit, cutoffId, 0.404752135f)
          == p.cutoff.valueToText(p.cutoff.toPlain(0.404752135f)));
    check(hostValueForText(host.unit, modeId, CFSTR("Hot")) == 2.f);

    auto text = CFOwned<CFStringRef>(
        AU::copyCFString(p.cutoff.valueToText(p.cutoff.toPlain(0.25f))));
    check(near(hostValueForText(host.unit, cutoffId, text.value), 0.25f, 1e-2));
};

auto tPortBypass = test("AU/aJucePortsAddedBypassIsTheBypassPropertyAlone") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    auto& plugin = host.plugin();
    const auto& list = plugin.parameters();
    auto bypass = list.bypassIndex();
    auto size = UInt32 {};
    auto writable = Boolean {};

    check(bypassInfo(host, size, writable) == noErr && writable);
    check(readBypass(host) == 0);

    check(writeBypass(host, 1) == noErr);
    check(readBypass(host) == 1);
    check(JuceFixtures::addedBypassOf(plugin) == 1.f);
    check(!hasGlobalParameter(host.unit, list.entry(bypass).hostId));

    // The editor's edit reaches property listeners, with no parameter event.
    auto log = PropertyLog {};
    listenForBypass(host, log);

    auto& edits = *plugin.hostEditListener();
    edits.beginParameterEdit(bypass);
    list[bypass].setValue(0.f);
    edits.performParameterEdit(bypass, 0.f);
    edits.endParameterEdit(bypass);
    check(log.bypass == 1);
    check(readBypass(host) == 0);

    // A held bypass drops the host's write.
    edits.beginParameterEdit(bypass);
    check(writeBypass(host, 1) == noErr);
    check(readBypass(host) == 0);
    edits.endParameterEdit(bypass);
};

auto tPortLegacy = test("AU/aJucePortWithLegacyIdsIsIndexed") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCELegacyIndex));
    auto& p = host.plugin().params;
    const auto& list = host.plugin().parameters();

    // The SDK's own indexed list: every parameter by its index, the added
    // bypass (the last index) left out.
    check(parameterListOf(host.unit)
          == std::vector<AudioUnitParameterID> {0, 1, 2, 3, 4, 5});
    check(host.hostIdOf(p.cutoff) == 0 && host.hostIdOf(p.quality) == 5);
    check(list.entry(list.bypassIndex()).hostId == 6);
    check(host.hostWrites(6, 1.f) != noErr);

    // JUCE's range still, but no value strings under legacy ids.
    auto mode = publishedInfo(host.unit, 1);
    check(mode.status == noErr && mode.name == "Mode");
    check(mode.info.maxValue == 2.f);

    auto result = OSStatus {};
    valueStringsOf(host.unit, 1, result);
    check(result != noErr);

    check(host.hostWrites(1, 2.f) == noErr);
    check(host.hostWrites(0, 0.5f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(p.mode.getIndex() == 2);
    check(near(p.cutoff.getValue(), p.cutoff.toPlain(0.5f), 1e-2));

    // A state round trip keeps every index's value.
    auto saved = CFOwned<CFPropertyListRef>(copyClassInfo(host));
    auto other = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCELegacyIndex));
    check(restoreClassInfo(other, saved.value) == noErr);
    check(other.plugin().params.mode.getIndex() == 2);
    check(other.hostValue(1) == 2.f);
};

auto tPortJuceState = test("AU/aJuceClassInfoRestoresIntoAJucePort") = []
{
    auto source = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = juceClassInfo(ours.value, JuceFixtures::blob());

    auto target = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    check(restoreClassInfo(target, info.value) == noErr);

    auto& p = target.plugin().params;
    check(target.plugin().legacyLoads == 1);
    check(near(p.cutoff.getValue(), 440.f, 1e-2));
    check(p.mode.getIndex() == 2);
    check(!p.enabled.isOn());
    check(near(p.voices.getValue(), 5.f));
    check(near(p.env.attack.getValue(), 0.25f));

    // Globals() holds them in JUCE's space, under JUCE's ids, which are ours.
    check(near(target.hostValue(798419949u), p.cutoff.toNormalized(440.f), 1e-5));
    check(target.hostValue(3357091u) == 2.f);
    check(target.hostValue(537889601u) == 0.f);
};

// Tamber Plug ports under IdScheme::TamberPlug (TamberPlugFixtures.h), against
// what Plug's own SVFFilter AU listed (auval and an AudioToolbox probe of the
// installed component): ids 0..8 in that order, and no BypassEffect of Plug's.

using TamberPlugFixtures::NewerSVFPort;
using TamberPlugFixtures::SparsePort;

std::vector<AudioUnitParameterID> idsUpTo(int count)
{
    auto ids = std::vector<AudioUnitParameterID> {};

    for (auto id = 0; id < count; ++id)
        ids.push_back(static_cast<AudioUnitParameterID>(id));

    return ids;
}

auto tPlugIds = test("AU/aTamberPlugPortListsPlugsIds") = []
{
    auto host = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));
    check(parameterListOf(host.unit)
          == idsUpTo(TamberPlugFixtures::svfParameterCount));

    for (auto id: idsUpTo(TamberPlugFixtures::svfParameterCount))
        check(publishedInfo(host.unit, id).status == noErr);

    check(publishedInfo(host.unit, 4).name == "BP Cutoff");
};

// The bypass the wrapper adds is in no list, so no Logic automation index
// moves, and the bypass property drives it.
auto tPlugBypass = test("AU/aTamberPlugPortsBypassIsTheBypassProperty") = []
{
    auto host = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));
    const auto& list = host.plugin().parameters();
    auto bypassId = list.entry(list.bypassIndex()).hostId;

    check(publishedInfo(host.unit, bypassId).status
          == kAudioUnitErr_InvalidParameter);
    check(!hasGlobalParameter(host.unit, bypassId));

    auto size = UInt32 {};
    auto writable = Boolean {};
    check(bypassInfo(host, size, writable) == noErr && writable);
    check(readBypass(host) == 0);

    check(writeBypass(host, 1) == noErr);
    check(readBypass(host) == 1);
    check(list[list.bypassIndex()].getValue() == 1.f);
};

auto tPlugSparse = test("AU/aTamberPlugPortSkipsAHiddenLeafsId") = []
{
    auto host = UnitHost<SparsePort>(plugPortComponentFor("Pspr"));
    check(parameterListOf(host.unit) == std::vector<AudioUnitParameterID> {0, 2});
    check(publishedInfo(host.unit, 1).status == kAudioUnitErr_InvalidParameter);
};

auto tPlugPostPort = test("AU/aTamberPlugPostPortParameterListsLast") = []
{
    auto host = UnitHost<NewerSVFPort>(plugPortComponentFor("Psv2"));
    auto expected = idsUpTo(TamberPlugFixtures::svfParameterCount);
    expected.push_back(MakeASound::hostIdFor("BP/Drive"));
    check(parameterListOf(host.unit) == expected);

    check(host.hostWrites(MakeASound::hostIdFor("BP/Drive"), 0.75f) == noErr);
    check(host.render(blockSize) == noErr);
    check(host.plugin().params.bandPass.drive.getValue() == 0.75f);
};

// Plug's AU info bit for bit: plain ranges, Indexed for anything with steps (a
// bool too), Generic otherwise, readable, writable and the CF name only, and
// no value strings.
auto tPlugInfo = test("AU/aTamberPlugPortPublishesPlugsInfo") = []
{
    constexpr auto plugFlags = kAudioUnitParameterFlag_IsReadable
                               | kAudioUnitParameterFlag_IsWritable
                               | kAudioUnitParameterFlag_HasCFNameString
                               | kAudioUnitParameterFlag_CFNameRelease;
    static_assert(plugFlags == 0xC8000010u);

    auto host = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));

    auto enable = publishedInfo(host.unit, 0);
    check(enable.info.minValue == 0.f && enable.info.maxValue == 1.f);
    check(enable.info.defaultValue == 0.f);
    check(enable.info.unit == kAudioUnitParameterUnit_Indexed);
    check(enable.info.flags == plugFlags);

    auto cutoff = publishedInfo(host.unit, 1);
    check(cutoff.info.unit == kAudioUnitParameterUnit_Generic);
    check(cutoff.info.flags == plugFlags);
    check(near(cutoff.info.defaultValue, 0.23299, 1e-5));

    auto result = OSStatus {};
    valueStringsOf(host.unit, 0, result);
    check(result != noErr);

    auto chorus = UnitHost<ChorusPort>(plugPortComponentFor("Pchr"));
    auto mode = publishedInfo(chorus.unit, 6);
    check(mode.name == "Mode");
    check(mode.info.maxValue == 1.f
          && mode.info.unit == kAudioUnitParameterUnit_Indexed);
    check(publishedInfo(chorus.unit, 1).info.maxValue == 10.f);
};

// A skewed float (curve Other), which MakeASound's own space publishes 0..1, is
// plain under Plug's, both ways through SetParameter and Globals().
auto tPlugPlain = test("AU/aTamberPlugPortsSkewedFloatIsPlain") = []
{
    auto host = UnitHost<GainPlugin>(plugPortComponentFor("Pgan"));
    auto& cutoff = host.plugin().params.filter.cutoff;
    auto id = host.hostIdOf(cutoff);
    check(id == 1u);

    auto info = publishedInfo(host.unit, id);
    check(info.info.minValue == 20.f && info.info.maxValue == 20000.f);
    check(near(info.info.defaultValue, 1000.f));
    check((info.info.flags & kAudioUnitParameterFlag_DisplayMask) == 0);

    check(host.hostWrites(id, 440.f) == noErr);
    check(host.render(blockSize) == noErr);
    check(near(cutoff.getValue(), 440.f, 1e-2));
    check(near(host.hostValue(id), 440.f, 1e-2));
};

// Plug's AU session loads into a TamberPlug port that has no loadLegacy: its
// document is a native one. Under MakeASound's own ids it is declined.
auto tPlugAsNative = test("AU/aTamberPlugPortReadsPlugsClassInfoWithNoReader") = []
{
    using TamberPlugFixtures::PlainChorusPort;
    using TamberPlugFixtures::PlainSVFPort;

    auto source = UnitHost<PlainSVFPort>(plugPortComponentFor("Pnsv"));
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = plugClassInfo(ours.value, TamberPlugFixtures::svfClassInfo);

    auto target = UnitHost<PlainSVFPort>(plugPortComponentFor("Pnsv"));
    check(restoreClassInfo(target, info.value) == noErr);
    check(TamberPlugFixtures::holdsSVFValues(target.plugin().params));

    // Globals() holds them under Plug's ids, which are the port's.
    check(near(target.hostValue(1), 0.4f));
    check(target.hostValue(6) == 0.f);

    auto chorusSource = UnitHost<PlainChorusPort>(plugPortComponentFor("Pnch"));
    auto chorusOurs = CFOwned<CFPropertyListRef>(copyClassInfo(chorusSource));
    auto chorusInfo =
        plugClassInfo(chorusOurs.value, TamberPlugFixtures::chorusClassInfo);

    auto chorus = UnitHost<PlainChorusPort>(plugPortComponentFor("Pnch"));
    check(restoreClassInfo(chorus, chorusInfo.value) == noErr);
    check(TamberPlugFixtures::holdsChorusValues(chorus.plugin().params));

    auto standIn = ScopedStandIn<PlainSVFPort>(Module::gainStandIn);
    auto nativeSource = UnitHost<PlainSVFPort>("Gain");
    auto nativeOurs = CFOwned<CFPropertyListRef>(copyClassInfo(nativeSource));
    auto nativeInfo =
        plugClassInfo(nativeOurs.value, TamberPlugFixtures::svfClassInfo);

    auto native = UnitHost<PlainSVFPort>("Gain");
    restoreClassInfo(native, nativeInfo.value);
    check(TamberPlugFixtures::holdsSVFDefaults(native.plugin().params));
};

// Restored from a worker, Plug's session sets the parameters before the restore
// returns, as ours does: the host reads and saves them at once, and a write it
// makes before the rest of the load runs stands.
auto tPlugAsNativeOffThread =
    test("AU/aTamberPlugClassInfoFromAWorkerSetsTheParametersAtOnce") = []
{
    using TamberPlugFixtures::PlainSVFPort;

    auto source = UnitHost<PlainSVFPort>(plugPortComponentFor("Pnsv"));
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = plugClassInfo(ours.value, TamberPlugFixtures::svfClassInfo);

    auto target = UnitHost<PlainSVFPort>(plugPortComponentFor("Pnsv"));
    auto status = OSStatus {-1};
    eacp::Threads::Thread([&] { status = restoreClassInfo(target, info.value); })
        .join();
    check(status == noErr);
    check(TamberPlugFixtures::holdsSVFValues(target.plugin().params));
    check(near(target.hostValue(1), 0.4f));
    check(target.hostValue(6) == 0.f);

    auto saved = CFPropertyListRef {};
    auto saveStatus = OSStatus {-1};
    eacp::Threads::Thread(
        [&]
        {
            auto size = UInt32 {sizeof(saved)};
            saveStatus = AudioUnitGetProperty(target.unit,
                                              kAudioUnitProperty_ClassInfo,
                                              kAudioUnitScope_Global,
                                              0,
                                              &saved,
                                              &size);
        })
        .join();
    check(saveStatus == noErr);

    auto owned = CFOwned<CFPropertyListRef>(saved);
    auto* dictionary = static_cast<CFDictionaryRef>(owned.value);
    check(CFDictionaryGetValue(dictionary, CFSTR("MakeASoundState")) != nullptr);

    auto again = UnitHost<PlainSVFPort>(plugPortComponentFor("Pnsv"));
    check(restoreClassInfo(again, owned.value) == noErr);
    check(TamberPlugFixtures::holdsSVFValues(again.plugin().params));

    check(target.hostWrites(1, 0.9f) == noErr);
    pumpFor(150);
    check(near(target.hostValue(1), 0.9f));
    check(near(target.plugin().params.highPass.cutoff.get(), 0.9f));
};

// What Plug's own SVFFilter and Chorus AUs published (TamberPlugFixtures.h),
// through the adapter.
template <typename P, size_t count>
void checkPlugsAU(FourCC code,
                  const TamberPlugFixtures::PlugParameter (&published)[count])
{
    auto host = UnitHost<P>(plugPortComponentFor(code));
    check(parameterListOf(host.unit) == idsUpTo(static_cast<int>(count)));

    for (auto id = 0; id < static_cast<int>(count); ++id)
    {
        const auto& plug = published[id];
        auto ours = publishedInfo(host.unit, static_cast<AudioUnitParameterID>(id));

        check(ours.status == noErr);
        check(ours.name == plug.name);
        check(ours.info.minValue == plug.minValue);
        check(ours.info.maxValue == plug.maxValue);
        check(near(ours.info.defaultValue, plug.defaultValue, 1e-5));
        check(ours.info.unit == plug.auUnit);
        check(ours.info.flags == TamberPlugFixtures::plugAUFlags);
    }
}

auto tPlugGoldens = test("AU/aTamberPlugPortPublishesWhatPlugsAUDid") = []
{
    checkPlugsAU<SVFPort>("Psvf", TamberPlugFixtures::svfPublished);
    checkPlugsAU<ChorusPort>("Pchr", TamberPlugFixtures::chorusPublished);
};

// What JUCE 8.0.12's own AU build of JucePort's twin published (JucePort.h):
// the list and every parameter's info, the clump JUCE gives a grouped
// parameter included (its group's index + 1).
void checkJucesAUInfo(AudioUnit unit,
                      AudioUnitParameterID id,
                      const JucePort::JucePublishedAU& juce)
{
    auto ours = publishedInfo(unit, id);
    check(ours.status == noErr);
    check(ours.info.minValue == juce.minValue);
    check(ours.info.maxValue == juce.maxValue);
    check(near(ours.info.defaultValue, juce.defaultValue, 1e-6));
    check(ours.info.unit == juce.unit);
    check(ours.info.flags == juce.flags);
    check(((juce.flags & JucePort::juceAUHasClump) != 0)
          == (std::string_view {juce.key} == "attack"));

    if ((juce.flags & JucePort::juceAUHasClump) != 0)
        check(ours.info.clumpID == 1);
}

// kAudioUnitProperty_ParameterClumpName as a host asks: the name, or the
// status of a refusal with an empty name.
std::pair<OSStatus, std::string> clumpNameOf(AudioUnit unit, UInt32 clumpId)
{
    auto info =
        AudioUnitParameterNameInfo {.inID = clumpId,
                                    .inDesiredLength = kAudioUnitParameterName_Full,
                                    .outName = nullptr};
    auto size = UInt32 {sizeof(info)};
    auto status = AudioUnitGetProperty(unit,
                                       kAudioUnitProperty_ParameterClumpName,
                                       kAudioUnitScope_Global,
                                       0,
                                       &info,
                                       &size);
    auto name = toUtf8(info.outName);

    if (info.outName != nullptr)
        CFRelease(info.outName);

    return {status, name};
}

// JUCE's twin's one group is clump 1, named after it.
auto tJuceClumps = test("AU/aJucePortsGroupIsAClumpAsInJuce") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    check(clumpNameOf(host.unit, 1)
          == std::pair<OSStatus, std::string> {noErr, "Envelope"});
    check(clumpNameOf(host.unit, 2).first != noErr);
};

// BitFuzzer's nested groups (TwinGroupPlugin) are the clumps its JUCE AU
// published: numbered in getSubgroups(true) order, each parameter in its
// innermost group's, named by the path of names joined by '-', the two "EQ"
// groups apart.
auto tTwinClumps = test("AU/nestedGroupsAreTheClumpsJuceGaveThem") = []
{
    auto host = UnitHost<TwinGroupPlugin>(twinGroupsComponent());

    for (const auto& juce: JucePort::twinGroupsUnits)
        check(clumpNameOf(host.unit, juce.clumpId)
              == std::pair<OSStatus, std::string> {noErr, juce.clumpName});

    for (const auto& juce: JucePort::twinGroupsParameters)
    {
        auto ours = publishedInfo(host.unit, juce.hostId);
        check(ours.status == noErr);
        check((ours.info.flags & kAudioUnitParameterFlag_HasClump) != 0);

        auto unit = std::find_if(std::begin(JucePort::twinGroupsUnits),
                                 std::end(JucePort::twinGroupsUnits),
                                 [&](const auto& u) { return u.id == juce.unit; });
        check(unit != std::end(JucePort::twinGroupsUnits));

        if (unit != std::end(JucePort::twinGroupsUnits))
            check(ours.info.clumpID == unit->clumpId);
    }

    // "In" is at the root, with no clump; and an id past the groups names none.
    auto in = publishedInfo(host.unit, Compat::juceStringHash("In") & 0x7fffffffu);
    check(in.status == noErr);
    check((in.info.flags & kAudioUnitParameterFlag_HasClump) == 0);
    check(clumpNameOf(host.unit, 5).first != noErr);
};

// Tamber Plug's AU had no clumps: its ports give none.
auto tPlugClumps = test("AU/aTamberPlugPortHasNoClumps") = []
{
    auto host = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));

    for (auto id: parameterListOf(host.unit))
        check((publishedInfo(host.unit, id).info.flags
               & kAudioUnitParameterFlag_HasClump)
              == 0);

    check(clumpNameOf(host.unit, 1).first != noErr);
};

auto tJuceGoldens = test("AU/aJucePortPublishesWhatJucesAUDid") = []
{
    auto host = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCE));
    auto expected = std::vector<AudioUnitParameterID> {};

    for (const auto& juce: JucePort::juceAU)
    {
        expected.push_back(juce.id);
        checkJucesAUInfo(host.unit, juce.id, juce);
    }

    check(parameterListOf(host.unit) == expected);

    // By index, in declaration order, under legacy ids.
    auto legacy = UnitHost<PortPlugin>(portComponentFor(IdScheme::JUCELegacyIndex));
    check(parameterListOf(legacy.unit) == idsUpTo(6));
    constexpr const char* declared[] = {
        "cutoff", "mode", "enabled", "voices", "attack", "quality"};

    for (auto index = 0; index < 6; ++index)
        for (const auto& juce: JucePort::juceAU)
            if (std::string_view {juce.key} == declared[index])
                checkJucesAUInfo(legacy.unit, static_cast<UInt32>(index), juce);
};

// A port with a reader of its own still reads through it.
auto tPlugReaderFirst = test("AU/aTamberPlugPortsOwnReaderStillComesFirst") = []
{
    auto source = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));
    auto ours = CFOwned<CFPropertyListRef>(copyClassInfo(source));
    auto info = plugClassInfo(ours.value, TamberPlugFixtures::svfClassInfo);

    auto target = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));
    check(restoreClassInfo(target, info.value) == noErr);
    check(target.plugin().legacyLoads == 1);
    check(TamberPlugFixtures::holdsSVFValues(target.plugin().params));

    // Refused, it falls back to the native read.
    auto refusing = UnitHost<SVFPort>(plugPortComponentFor("Psvf"));
    refusing.plugin().refuse = true;
    check(restoreClassInfo(refusing, info.value) == noErr);
    check(refusing.plugin().legacyLoads == 1);
    check(TamberPlugFixtures::holdsSVFValues(refusing.plugin().params));
};

// AutomationPlugin under the Gain entry's codes, automated through
// AudioUnitScheduleParameters.
struct AutomationUnit
{
    const ParameterChange& change(int i) const { return plugin.changes[i]; }

    ScopedStandIn<AutomationPlugin> standIn {Module::gainStandIn};
    UnitHost<AutomationPlugin> host {"Gain"};
    AutomationPlugin& plugin = host.plugin();
    AutomationParams& params = plugin.params;
    AudioUnitParameterID amount = host.hostIdOf(params.amount);
    AudioUnitParameterID mode = host.hostIdOf(params.mode);
    AudioUnitParameterID level = host.hostIdOf(params.level);
};

bool isStep(const ParameterChange& change, int index, int offset, float value)
{
    return change.index == index && change.sampleOffset == offset
           && change.rampSamples == 0 && near(change.value, value);
}

// Parameter `index` at `sample` by the changes the plugin last saw.
float seenAt(const AutomationPlugin& plugin, int index, int sample, float fallback)
{
    auto value = fallback;

    for (auto i = 0; i < plugin.numChanges; ++i)
    {
        const auto& change = plugin.changes[i];

        if (change.index == index && change.sampleOffset <= sample)
            value = change.valueAt(sample);
    }

    return value;
}

auto tScheduledOffsets = test("AU/scheduledEventsLandAtTheirOffsets") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    check(host.schedule(unit.amount, 0.75f, 40) == noErr);
    check(host.schedule(unit.amount, 0.25f, 10) == noErr);
    check(host.schedule(unit.level, 0.2f, 5) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 3);
    check(isStep(unit.change(0), 2, 5, 0.2f));
    check(isStep(unit.change(1), 0, 10, 0.25f));
    check(isStep(unit.change(2), 0, 40, 0.75f));
    check(near(unit.change(1).previousValue, 0.f));
    check(near(unit.plugin.amountSeen, 0.75f));
    check(near(host.hostValue(unit.amount), 0.75f));
    check(near(host.hostValue(unit.level), 0.2f));

    // An event belongs to one render.
    check(host.render(maxBlock) == noErr);
    check(unit.plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 0.75f));
};

auto tScheduledRamp = test("AU/aScheduledRampWithinABlockIsALine") = []
{
    auto unit = AutomationUnit {};

    check(unit.host.scheduleRamp(unit.amount, 8, 32, 0.2f, 1.f) == noErr);
    check(unit.host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 2);
    check(isStep(unit.change(0), 0, 8, 0.2f));
    check(unit.change(1).sampleOffset == 8);
    check(unit.change(1).rampSamples == 32);
    check(near(unit.change(1).previousValue, 0.2f));
    check(near(seenAt(unit.plugin, 0, 24, 0.f), 0.6f));
    check(near(unit.plugin.amountSeen, 1.f));
    check(near(unit.host.hostValue(unit.amount), 1.f));
};

auto tResentRamp = test("AU/aRampResentOverBuffersIsOneLine") = []
{
    auto unit = AutomationUnit {};
    auto line = [](int sample)
    { return std::clamp(static_cast<float>(sample - 32) / 160.f, 0.f, 1.f); };

    for (auto block = 0; block < 3; ++block)
    {
        auto start = block * maxBlock;
        check(unit.host.scheduleRamp(unit.amount, 32 - start, 160, 0.f, 1.f)
              == noErr);
        check(unit.host.render(maxBlock) == noErr);

        for (auto s = 0; s < maxBlock; ++s)
            if (start + s >= 32)
                check(near(seenAt(unit.plugin, 0, s, 0.f), line(start + s)));

        check(near(unit.plugin.amountSeen, line(start + maxBlock)));
        check(near(unit.host.hostValue(unit.amount), line(start + maxBlock)));
    }

    check(unit.host.render(maxBlock) == noErr);
    check(unit.plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 1.f));
};

auto tRampEndKept = test("AU/aRampedEventKeepsItsEndValue") = []
{
    auto unit = AutomationUnit {};

    check(unit.host.scheduleRamp(unit.amount, 0, 16, 0.f, 0.8f) == noErr);
    check(unit.host.render(maxBlock) == noErr);
    check(near(unit.plugin.amountSeen, 0.8f));
    check(near(unit.host.hostValue(unit.amount), 0.8f));

    // One that ended before this buffer lands its end at the start.
    check(unit.host.scheduleRamp(unit.amount, -100, 50, 0.8f, 0.3f) == noErr);
    check(unit.host.render(maxBlock) == noErr);
    check(unit.plugin.numChanges == 1);
    check(isStep(unit.change(0), 0, 0, 0.3f));
    check(near(unit.params.amount.getValue(), 0.3f));
};

auto tScheduledDiscrete = test("AU/aScheduledRampOnADiscreteParameterSteps") = []
{
    auto unit = AutomationUnit {};

    check(unit.host.scheduleRamp(unit.mode, 10, 40, 0.f, 3.f) == noErr);
    check(unit.host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 1);
    check(isStep(unit.change(0), 1, 10, unit.params.mode.toNormalized(3.f)));
    check(unit.params.mode.getIndex() == 3);
    check(near(unit.host.hostValue(unit.mode), 3.f));
};

auto tScheduledReadBack = test("AU/getParameterReadsBackWhatWasScheduled") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    // Nothing moves before the render the event belongs to.
    check(host.schedule(unit.amount, 0.6f, 20) == noErr);
    check(near(host.hostValue(unit.amount), 0.f));
    check(near(unit.params.amount.getValue(), 0.f));

    check(host.render(maxBlock) == noErr);
    check(near(host.hostValue(unit.amount), 0.6f));

    // Mid-ramp, the value at the block's end; then the ramp's end.
    check(host.scheduleRamp(unit.amount, 0, 128, 0.6f, 1.f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(near(host.hostValue(unit.amount), 0.8f));

    check(host.scheduleRamp(unit.amount, -64, 128, 0.6f, 1.f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(near(host.hostValue(unit.amount), 1.f));
};

auto tScheduledNotEchoed = test("AU/scheduledAutomationIsNotEchoed") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;
    auto log = GestureLog {};
    auto listener = listenForValues(host, log, {unit.amount, unit.mode, unit.level});

    check(host.schedule(unit.amount, 0.3f, 10) == noErr);
    check(host.scheduleRamp(unit.level, 0, 100, 0.5f, 0.1f) == noErr);
    check(host.scheduleRamp(unit.mode, 0, 10, 0.f, 2.f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(host.scheduleRamp(unit.level, -maxBlock, 100, 0.5f, 0.1f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(host.render(maxBlock) == noErr);
    pumpFor(150);
    check(log.types.empty());

    // A move of the plugin's own still reaches the listener.
    unit.params.amount.setValue(0.9f);
    check(host.render(maxBlock) == noErr);
    check(pumpUntil([&] { return !log.types.empty(); }));
    check(log.ids[0] == unit.amount);

    AUListenerDispose(listener);
};

auto tScheduledHeld = test("AU/aHeldParameterDropsScheduledEvents") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;
    auto& listener = *unit.plugin.hostEditListener();

    listener.beginParameterEdit(0);
    unit.params.amount.setValue(0.4f);
    listener.performParameterEdit(0, 0.4f);

    check(host.schedule(unit.amount, 0.9f, 10) == noErr);
    check(host.scheduleRamp(unit.amount, 20, 100, 0.9f, 0.1f) == noErr);
    check(host.schedule(unit.level, 0.8f, 30) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 1);
    check(isStep(unit.change(0), 2, 30, 0.8f));
    check(near(unit.params.amount.getValue(), 0.4f));
    check(near(host.hostValue(unit.amount), 0.4f));

    listener.endParameterEdit(0);
};

auto tScheduledState = test("AU/stateSavedAroundAScheduleIsConsistent") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    check(host.hostWrites(unit.amount, 0.2f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(host.schedule(unit.amount, 0.6f, 20) == noErr);
    auto before = CFOwned<CFPropertyListRef>(copyClassInfo(host));

    check(host.render(maxBlock) == noErr);
    check(pumpUntil([&] { return unit.plugin.isStateSnapshotCurrent(); }));
    auto after = CFOwned<CFPropertyListRef>(copyClassInfo(host));

    auto target = UnitHost<AutomationPlugin>("Gain");
    auto& amount = target.plugin().params.amount;

    check(restoreClassInfo(target, before.value) == noErr);
    check(near(amount.getValue(), 0.2f));
    check(near(target.hostValue(unit.amount), 0.2f));

    check(restoreClassInfo(target, after.value) == noErr);
    check(near(amount.getValue(), 0.6f));
    check(near(target.hostValue(unit.amount), 0.6f));
};

auto tSetParameterUnchanged = test("AU/setParameterAtOffsetZeroLandsAtOnce") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    check(host.hostWrites(unit.amount, 0.3f) == noErr);
    check(near(unit.params.amount.getValue(), 0.3f));
    check(near(host.hostValue(unit.amount), 0.3f));

    check(host.render(maxBlock) == noErr);
    check(unit.plugin.numChanges == 0);
    check(near(unit.plugin.amountSeen, 0.3f));
};

auto tScheduleThenRestore = test("AU/aRestoreDropsWhatWasScheduledBeforeIt") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    check(host.hostWrites(unit.amount, 0.2f) == noErr);
    check(host.render(maxBlock) == noErr);
    check(pumpUntil([&] { return unit.plugin.isStateSnapshotCurrent(); }));
    auto saved = CFOwned<CFPropertyListRef>(copyClassInfo(host));

    check(host.schedule(unit.amount, 0.9f, 0) == noErr);
    check(restoreClassInfo(host, saved.value) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 0.2f));
    check(near(host.hostValue(unit.amount), 0.2f));
};

auto tScheduleUninitialized = test("AU/aScheduleWhileUninitializedLandsAtOnce") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;
    check(AudioUnitUninitialize(host.unit) == noErr);

    check(host.schedule(unit.amount, 0.7f, 10) == noErr);
    check(host.scheduleRamp(unit.level, 0, 10, 0.f, 0.1f) == noErr);
    check(near(host.hostValue(unit.amount), 0.7f));
    check(near(unit.params.amount.getValue(), 0.7f));
    check(near(unit.params.level.getValue(), 0.5f));

    auto saved = CFOwned<CFPropertyListRef>(copyClassInfo(host));
    auto target = UnitHost<AutomationPlugin>("Gain");
    check(restoreClassInfo(target, saved.value) == noErr);
    check(near(target.plugin().params.amount.getValue(), 0.7f));

    check(host.initialize() == noErr);
    check(host.render(maxBlock) == noErr);
    check(unit.plugin.numChanges == 0);
    check(near(unit.plugin.amountSeen, 0.7f));
};

// Two stereo outputs, automated as AutomationPlugin.
struct TwoOutputAutomation : AutomationPlugin
{
    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::instrument();
        layout.outputs.add({"Aux", 2, false});
        return layout;
    }
};

// Each pull runs the host's pre-render notify, where it schedules, but only the
// first of a timestamp renders: the later pull's events go with it.
auto tScheduledTwoOutputs =
    test("AU/eventsScheduledForAPullThatRendersNothingGo") = []
{
    auto standIn = ScopedStandIn<TwoOutputAutomation>(Module::echoStandIn);
    auto host = UnitHost<TwoOutputAutomation>("Echo");
    auto& plugin = host.plugin();
    auto amount = host.hostIdOf(plugin.params.amount);
    check(host.outputs.size() == 2);

    check(host.schedule(amount, 0.3f, 10) == noErr);
    check(host.render(maxBlock, true, 0) == noErr);
    check(plugin.processed == 1);
    check(isStep(plugin.changes[0], 0, 10, 0.3f));

    check(host.schedule(amount, 0.9f, 5) == noErr);
    host.sampleTime -= maxBlock;
    check(host.render(maxBlock, true, 1) == noErr);
    check(plugin.processed == 1);

    check(host.render(maxBlock, true, 0) == noErr);
    check(plugin.processed == 2);
    check(plugin.numChanges == 0);
    check(near(plugin.params.amount.getValue(), 0.3f));
};

auto tSetAfterSchedule = test("AU/setParameterAfterAScheduleWins") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    check(host.schedule(unit.amount, 0.9f, 10) == noErr);
    check(host.scheduleRamp(unit.amount, 0, 64, 0.f, 1.f) == noErr);
    check(host.schedule(unit.level, 0.1f, 20) == noErr);
    check(host.hostWrites(unit.amount, 0.2f) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 1);
    check(isStep(unit.change(0), 2, 20, 0.1f));
    check(near(unit.params.amount.getValue(), 0.2f));
    check(near(host.hostValue(unit.amount), 0.2f));
};

// Past the staging list's room each parameter keeps its latest event, which
// lands untimed at the block's end.
auto tScheduleOverflow = test("AU/eventsPastTheStagingRoomStillLand") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    for (auto i = 0; i < 600; ++i)
        check(host.schedule(unit.amount, i == 599 ? 0.77f : 0.1f, i % maxBlock)
              == noErr);

    check(host.schedule(unit.level, 0.15f, 3) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.totalChanges > 500);
    check(near(unit.plugin.amountSeen, 0.77f));
    check(near(host.hostValue(unit.amount), 0.77f));
    check(near(unit.params.level.getValue(), 0.15f));
    check(near(host.hostValue(unit.level), 0.15f));

    check(host.render(maxBlock) == noErr);
    check(unit.plugin.totalChanges == 0);
};

auto tScheduleOtherScopes = test("AU/otherScopesAndUnknownIdsScheduleNothing") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    auto events = std::array<AudioUnitParameterEvent, 2> {};
    events[0] = {.scope = kAudioUnitScope_Input,
                 .parameter = unit.amount,
                 .eventType = kParameterEvent_Immediate};
    events[0].eventValues.immediate = {.bufferOffset = 0, .value = 0.9f};
    events[1] = {.scope = kAudioUnitScope_Global,
                 .parameter = 0x7eadbeef,
                 .eventType = kParameterEvent_Ramped};
    events[1].eventValues.ramp = {.startBufferOffset = 0,
                                  .durationInFrames = 10,
                                  .startValue = 0.f,
                                  .endValue = 1.f};

    check(AudioUnitScheduleParameters(host.unit, events.data(), 2) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 0.f));
    check(near(host.hostValue(unit.amount), 0.f));
};

auto tScheduleBeyond = test("AU/eventsBeyondTheBlock") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    // A step lands on the last sample; a ramp that starts later is the next
    // buffer's, which the host sends again.
    check(host.schedule(unit.amount, 0.4f, 1000) == noErr);
    check(host.scheduleRamp(unit.level, 100, 50, 0.f, 1.f) == noErr);
    check(host.render(maxBlock) == noErr);

    check(unit.plugin.numChanges == 1);
    check(isStep(unit.change(0), 0, maxBlock - 1, 0.4f));
    check(near(unit.params.level.getValue(), 0.5f));
    check(near(host.hostValue(unit.level), 0.5f));
};

auto tScheduleEmptyBlock = test("AU/anEmptyRenderLandsWhatWasScheduled") = []
{
    auto unit = AutomationUnit {};
    auto& host = unit.host;

    check(host.schedule(unit.amount, 0.5f, 10) == noErr);
    check(host.render(0) == noErr);

    check(near(unit.params.amount.getValue(), 0.5f));
    check(near(host.hostValue(unit.amount), 0.5f));

    check(host.render(maxBlock) == noErr);
    check(unit.plugin.numChanges == 0);
};

// Moves `level` after reading the block, while asked to.
struct MovingAutomationPlugin : AutomationPlugin
{
    void process(ProcessContext& context) noexcept override
    {
        AutomationPlugin::process(context);

        if (moveLevelTo >= 0.f)
            params.level.setValue(moveLevelTo);
    }

    float moveLevelTo = -1.f;
};

auto tMoveWhileAutomated = test("AU/aPluginMoveInAnAutomatedBlockIsReported") = []
{
    auto standIn = ScopedStandIn<MovingAutomationPlugin>(Module::gainStandIn);
    auto host = UnitHost<MovingAutomationPlugin>("Gain");
    auto level = host.hostIdOf(host.plugin().params.level);
    auto log = GestureLog {};
    auto listener = listenForValues(host, log, {level});

    host.plugin().moveLevelTo = 0.9f;
    check(host.schedule(level, 0.2f, 10) == noErr);
    check(host.render(maxBlock) == noErr);

    host.plugin().moveLevelTo = -1.f;
    check(host.render(maxBlock) == noErr);
    check(pumpUntil([&] { return !log.types.empty(); }));
    check(near(log.values.back(), 0.9f));
    check(near(host.hostValue(level), 0.9f));

    AUListenerDispose(listener);
};

// Each end of a block lands exactly, in the host's space, whichever space a
// curve publishes.
auto tSkewedRamp = test("AU/aRampOnASkewedParameterEndsTheBlockExactly") = []
{
    auto curves = ScopedStandIn<CurvePlugin>(Module::gainStandIn);
    auto host = UnitHost<CurvePlugin>("Gain");
    auto& p = host.plugin().params;

    // From `from` to `to` (plain) over 128 frames, `start` into this block.
    auto rampAndCheck = [&](FloatParam& param, SInt32 start, float from, float to)
    {
        auto hostFrom = AU::toHostValue(param, from);
        auto hostTo = AU::toHostValue(param, to);
        auto end =
            hostFrom
            + (hostTo - hostFrom) * static_cast<float>(maxBlock - start) / 128.f;
        auto id = host.hostIdOf(param);

        check(host.scheduleRamp(id, start, 128, hostFrom, hostTo) == noErr);
        check(host.render(maxBlock) == noErr);
        check(near(host.hostValue(id), end));
        check(near(param.getValue(), AU::fromHostValue(param, end), 1e-3));
    };

    rampAndCheck(p.skewed, 0, 20.f, 80.f);
    rampAndCheck(p.squareRoot, -32, 20.f, 100.f);
};
} // namespace
} // namespace AUTests
