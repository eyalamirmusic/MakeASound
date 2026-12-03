// The AUv3 adapter hosted in-process as an app hosts it: the registered subclass,
// buses and channel capabilities, a whole render through renderBlock and through
// the internal block with events, the parameter tree and its text, the edit gate
// and automation gestures, both state forms, MIDI in and out, reset, latency and
// bypass.

#include "AUv3TestHost.h"
#include "JuceFixtures.h"
#include "TamberPlugFixtures.h"

#include <MakeASound/Plugin/AUv3/Parameters.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/ThreadUtils.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <string>

using namespace nano;
using namespace TestPlugins;
using namespace AUv3Host;

// Counts the KVO notifications it receives, per key.
@interface MakeASoundAUv3TestKeyObserver : NSObject
@property(nonatomic, strong) NSCountedSet<NSString*>* counts;
@end

@implementation MakeASoundAUv3TestKeyObserver
- (instancetype)init
{
    self = [super init];
    _counts = [NSCountedSet set];
    return self;
}

- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary*)change
                       context:(void*)context
{
    [_counts addObject:keyPath];
}
@end

namespace
{
using Module::ScopedStandIn;

struct LatencyParams : ParameterGroup
{
    LatencyParams() { add(latency); }

    FloatParam latency {"Latency", 0.f, 1000.f, 0.f};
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

bool near(double a, double b, double tolerance = 1e-4)
{
    return std::abs(a - b) < tolerance;
}

template <typename Predicate>
bool pumpUntil(Predicate ready)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {5000});
}

void pumpFor(int milliseconds)
{
    eacp::Threads::runEventLoopFor(eacp::Time::MS {milliseconds});
}

NSString* toNSString(std::string_view text)
{
    return [[NSString alloc] initWithBytes:text.data()
                                    length:text.size()
                                  encoding:NSUTF8StringEncoding];
}

std::string toUtf8(NSString* text)
{
    return text != nil ? std::string(text.UTF8String) : std::string {};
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

// Observes `key` on the unit while it lives.
struct ScopedKeyObserver
{
    ScopedKeyObserver(AUAudioUnit* unitToWatch, NSString* keyToWatch)
        : unit(unitToWatch)
        , key(keyToWatch)
    {
        [unit addObserver:observer forKeyPath:key options:0 context:nullptr];
    }

    ~ScopedKeyObserver() { [unit removeObserver:observer forKeyPath:key]; }

    ScopedKeyObserver(const ScopedKeyObserver&) = delete;
    ScopedKeyObserver& operator=(const ScopedKeyObserver&) = delete;

    int count() const
    {
        return static_cast<int>([observer.counts countForObject:key]);
    }

    AUAudioUnit* unit;
    NSString* key;
    MakeASoundAUv3TestKeyObserver* observer = [MakeASoundAUv3TestKeyObserver new];
};

template <typename P>
void scheduleMidi(UnitHost<P>& host,
                  int offset,
                  std::initializer_list<uint8_t> bytes)
{
    auto data = std::vector<uint8_t>(bytes);
    host.unit.scheduleMIDIEventBlock(static_cast<AUEventSampleTime>(host.sampleTime)
                                         + offset,
                                     0,
                                     static_cast<NSInteger>(data.size()),
                                     data.data());
}

auto tRegistered = test("AUv3/aRegisteredSubclassInstantiatesInProcess") = []
{
    // A type the v2 suite never registers, so the lookup can only find ours.
    auto desc = descriptionFor("Echo");
    desc.componentType = kAudioUnitType_MusicEffect;
    registerSubclass(desc);

    struct Result
    {
        AUAudioUnit* unit = nil;
        bool done = false;
    };

    auto result = Result {};
    auto* into = &result;
    Module::lastCreated = nullptr;

    [AUAudioUnit instantiateWithComponentDescription:desc
                                             options:inProcessOption()
                                   completionHandler:^(AUAudioUnit* unit, NSError*) {
                                     into->unit = unit;
                                     into->done = true;
                                   }];

    check(pumpUntil([&] { return result.done; }));
    auto* created = result.unit;
    check(created != nil);
    check([created isKindOfClass:AUv3::audioUnitClass()]);
    check(Module::lastCreated != nullptr);
    check(Module::lastCreated->format() == PluginFormat::AUv3);
    check(Module::lastCreated->name() == "Synth");

    result.unit = nil;
};

auto tUnknown = test("AUv3/aCodeTheModuleDoesNotShipInstantiatesNothing") = []
{
    auto unknown = descriptionFor("Gain");
    unknown.componentSubType = FourCC("Nope").toUint32();

    auto otherMaker = descriptionFor("Gain");
    otherMaker.componentManufacturer = FourCC("Othr").toUint32();

    for (const auto& desc: {unknown, otherMaker})
    {
        auto* error = static_cast<NSError*>(nil);
        check(instantiate(desc, &error) == nil);
        check(error != nil && error.code == kAudioUnitErr_InvalidProperty);
    }
};

auto tBuses = test("AUv3/busesFollowTheLayout") = []
{
    auto gain = UnitHost<GainPlugin>("Gain", Start::Open);
    check(gain.unit.inputBusses.count == 1);
    check(gain.unit.outputBusses.count == 1);

    for (auto input: {true, false})
    {
        auto* format = gain.bus(input, 0).format;
        check(format.channelCount == 2);
        check(format.commonFormat == AVAudioPCMFormatFloat32);
        check(!format.isInterleaved);
    }

    const auto layout = gain.plugin().getBusLayout();
    check(toUtf8(gain.bus(true, 0).name) == layout.inputs[0].name);
    check(gain.unit.MIDIOutputNames.count == 0);

    auto echo = UnitHost<SynthPlugin>("Echo", Start::Open);
    check(echo.unit.inputBusses.count == 0);
    check(echo.unit.outputBusses.count == 1);
    check([echo.unit.MIDIOutputNames isEqualToArray:@[ @"MIDI Out" ]]);
};

auto tCapabilities = test("AUv3/channelCapabilitiesAreWhatThePluginAccepts") = []
{
    auto gain = UnitHost<GainPlugin>("Gain", Start::Open);
    check([gain.unit.channelCapabilities isEqualToArray:@[ @1, @1, @2, @2 ]]);

    auto echo = UnitHost<SynthPlugin>("Echo", Start::Open);
    check([echo.unit.channelCapabilities isEqualToArray:@[ @0, @2 ]]);
};

auto tMono = test("AUv3/monoIsReachedOneBusAtATime") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    check(!host.setChannels(true, 0, 3));
    check(host.setChannels(true, 0, 1));
    check(host.setChannels(false, 0, 1));
    check(host.allocate());

    const auto& layout = host.plugin().spec.layout;
    check(layout.getMainInputChannels() == 1);
    check(layout.getMainOutputChannels() == 1);

    fillRamp(host.inputs[0]);
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][10] == host.inputs[0].storage[0][10]);

    // Never while the render resources are allocated.
    check(!host.setChannels(true, 0, 2));
};

auto tOfflineSpec = test("AUv3/renderingOfflineReachesAllocationAsOffline") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    host.unit.renderingOffline = YES;
    check(host.allocate());
    check(host.plugin().spec.isOffline);
    check(host.render(maxBlock) == noErr);
    check(host.plugin().offline);

    [host.unit deallocateRenderResources];
    host.unit.renderingOffline = NO;
    check(host.allocate());
    check(!host.plugin().spec.isOffline);
    check(host.render(maxBlock) == noErr);
    check(!host.plugin().offline);
};

// As JUCE's wrapper: a change while allocated prepares again at once, at the
// allocation's rate and maximum, and the next block agrees; the same value
// again prepares nothing.
auto tOfflineAgain = test("AUv3/renderingOfflineWhileAllocatedPreparesAgain") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    auto prepares = plugin.prepares;
    auto resets = plugin.resets;
    check(!plugin.spec.isOffline);

    host.unit.renderingOffline = YES;
    check(plugin.prepares == prepares + 1);
    check(plugin.resets == resets + 1);
    check(plugin.spec.isOffline);
    check(plugin.spec.sampleRate == sampleRate);
    check(plugin.spec.maxBlockSize == maxBlock);
    check(host.render(maxBlock) == noErr);
    check(plugin.offline);

    host.unit.renderingOffline = YES;
    check(plugin.prepares == prepares + 1);

    host.unit.renderingOffline = NO;
    check(plugin.prepares == prepares + 2);
    check(!plugin.spec.isOffline);
    check(host.render(maxBlock) == noErr);
    check(!plugin.offline);

    host.unit.renderingOffline = NO;
    check(plugin.prepares == prepares + 2);

    // Not allocated: the next allocation takes it.
    [host.unit deallocateRenderResources];
    host.unit.renderingOffline = YES;
    check(plugin.prepares == prepares + 2);
};

// The render block may be running on the host's realtime thread: a block it
// renders while that prepare runs is silence and never reaches the plugin.
auto tOfflineSilence = test("AUv3/aRenderDuringAnOfflinePrepareIsSilent") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    auto processed = plugin.processed;
    auto status = AUAudioUnitStatus {-1};
    auto silent = false;
    host.inputs[0].fill(0.5f);

    plugin.duringPrepare = [&]
    {
        host.outputs[0].fill(1.f);
        status = host.render(maxBlock);
        silent = host.renderedSample(0, 0) == 0.f
                 && host.renderedSample(1, maxBlock - 1) == 0.f;
    };

    host.unit.renderingOffline = YES;
    plugin.duringPrepare = {};
    check(status == noErr);
    check(silent);
    check(plugin.processed == processed);

    check(host.render(maxBlock) == noErr);
    check(plugin.processed == processed + 1);
    check(host.renderedSample(0, 0) != 0.f);
};

auto tRefusedPair = test("AUv3/aRefusedPairFailsAllocation") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    check(host.setChannels(true, 0, 1));
    check(!host.allocate());
    check(host.plugin().spec.sampleRate == 0);

    check(host.setChannels(false, 0, 1));
    check(host.allocate());

    auto echo = UnitHost<SynthPlugin>("Echo", Start::Open);
    check(!echo.setChannels(false, 0, 1));
};

auto tPrepare = test("AUv3/allocatingPreparesThePlugin") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();

    check(plugin.spec.sampleRate == 48000);
    check(plugin.spec.maxBlockSize == maxBlock);
    check(plugin.spec.layout == BusLayout::stereoInOut());
    check(plugin.formatAtConstruction == PluginFormat::Unknown);
    check(plugin.formatAtPrepare == PluginFormat::AUv3);
    check(plugin.resets == 1);

    check(host.allocate(44100.0, 32));
    check(plugin.spec.sampleRate == 44100);
    check(plugin.spec.maxBlockSize == 32);
};

auto tFractionalRate = test("AUv3/aFractionalRateReachesThePluginUnrounded") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();

    check(host.allocate(44055.94, maxBlock));
    check(plugin.spec.sampleRate == 44055.94);
    check(plugin.spec.roundedSampleRate() == 44056);

    check(host.allocate(48047.5, maxBlock));
    check(plugin.spec.sampleRate == 48047.5);
};

auto tUnity = test("AUv3/aBlockAtUnityPassesTheInput") = []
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

auto tNullData = test("AUv3/nullOutputDataIsGivenTheUnitsOwnBuffers") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    fillRamp(host.inputs[0]);

    check(host.render(maxBlock, false) == noErr);
    check(host.rendered->mBuffers[0].mData != nullptr);
    check(host.rendered->mBuffers[0].mData != host.outputs[0].storage[0].data());

    for (auto s = 0; s < maxBlock; ++s)
        check(host.renderedSample(1, s) == host.inputs[0].storage[1][s]);
};

auto tRenderLimits = test("AUv3/aRenderOutsideTheContractIsRefused") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);
    host.outputs.emplace_back(2);
    host.internal = host.unit.internalRenderBlock;

    check(host.renderEvents(maxBlock, nullptr) == kAudioUnitErr_Uninitialized);
    check(host.plugin().processed == 0);

    check(host.allocate());
    check(host.render(maxBlock + 1) == kAudioUnitErr_TooManyFramesToProcess);
    check(host.plugin().processed == 0);

    check(host.render(0) == noErr);
};

auto tUnconnected = test("AUv3/anUnconnectedInputRendersSilence") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    host.connectInputs = false;

    host.outputs[0].fill(1.f);
    check(host.render(maxBlock) == noErr);
    check(host.plugin().processed == 1);

    for (const auto& channel: host.outputs[0].storage)
        for (auto s = 0; s < maxBlock; ++s)
            check(channel[s] == 0.f);
};

auto tPlayhead = test("AUv3/thePlayheadComesFromTheHostsBlocks") = []
{
    auto host = UnitHost<GainPlugin>("Gain", Start::Open);

    host.unit.transportStateBlock = ^BOOL(AUHostTransportStateFlags* flags,
                                          double* position,
                                          double* cycleStart,
                                          double* cycleEnd) {
      *flags = AUHostTransportStateMoving | AUHostTransportStateCycling;
      *position = 96000.0;
      *cycleStart = 4.0;
      *cycleEnd = 8.0;
      return YES;
    };

    host.unit.musicalContextBlock = ^BOOL(double* tempo,
                                          double* numerator,
                                          NSInteger* denominator,
                                          double* beat,
                                          NSInteger* toNextBeat,
                                          double* downbeat) {
      *tempo = 90.0;
      *numerator = 3.0;
      *denominator = 4;
      *beat = 6.5;
      *toNextBeat = 0;
      *downbeat = 6.0;
      return YES;
    };

    check(host.allocate());
    host.sampleTime = 4800.0;
    check(host.render(maxBlock) == noErr);

    const auto& playhead = host.plugin().playhead;
    check(playhead.isValid && playhead.isPlaying && playhead.isLooping);
    check(playhead.sampleTime == 96000);
    check(playhead.bpm == 90.0);
    check(playhead.timeSignature.numerator == 3);
    check(playhead.ppqPosition == 6.5 && playhead.barStartPpq == 6.0);
    check(playhead.loopStartPpq == 4.0 && playhead.loopEndPpq == 8.0);
};

auto tPlayheadFallback = test("AUv3/withNoTransportThePlayheadIsTheStreamClock") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    host.sampleTime = 4800.0;

    check(host.render(maxBlock) == noErr);
    check(!host.plugin().playhead.isValid);
    check(host.plugin().playhead.sampleTime == 4800);

    // Nothing supplied, every value its default.
    const auto& playhead = host.plugin().playhead;
    check(playhead.bpm == 120.0 && !playhead.hasTempo);
    check(playhead.timeSignature.numerator == 4);
    check(playhead.timeSignature.denominator == 4 && !playhead.hasTimeSignature);
    check(playhead.ppqPosition == 0.0 && !playhead.hasPpqPosition);
    check(!playhead.hasBarStart && !playhead.hasLoopPoints);
};

auto tTwoOutputs =
    test("AUv3/everyOutputBusCarriesItsBlockWhicheverRendersFirst") = []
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

    check(host.render(maxBlock, false, 1) == noErr);
    check(host.renderedSample(0, 0) == 0.75f);
};

auto tTree = test("AUv3/theParameterTreeMirrorsTheList") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    const auto& list = host.plugin().parameters();
    const auto& params = host.plugin().params;
    auto* tree = host.unit.parameterTree;

    check(static_cast<int>(tree.allParameters.count) == list.size());

    for (auto i = 0; i < list.size(); ++i)
    {
        const auto& entry = list.entry(i);
        const auto& param = list[i];
        auto* node = tree.allParameters[static_cast<NSUInteger>(i)];

        check(node.address == entry.hostId);
        check(toUtf8(node.identifier) == entry.id);
        check(toUtf8(node.displayName) == entry.displayName);
        // The v2 info's space: the cutoff's skew is no display flag's, so 0..1.
        auto normalized = &param == &params.filter.cutoff;
        check(node.minValue == (normalized ? 0.f : param.minValue()));
        check(node.maxValue == (normalized ? 1.f : param.maxValue()));
        check(near(node.value,
                   normalized ? param.toNormalized(param.defaultValue())
                              : param.defaultValue()));
        check((node.flags & kAudioUnitParameterFlag_IsReadable) != 0);
        check((node.flags & kAudioUnitParameterFlag_IsWritable) != 0);
        check((node.flags & kAudioUnitParameterFlag_IsHighResolution) != 0);

        auto hasStrings = &param == &params.mode || &param == &params.bypass;
        check(((node.flags & kAudioUnitParameterFlag_ValuesHaveStrings) != 0)
              == hasStrings);
        check((node.valueStrings != nil) == hasStrings);

        auto expectedUnit = &param == &params.mode ? kAudioUnitParameterUnit_Indexed
                            : &param == &params.bypass
                                ? kAudioUnitParameterUnit_Boolean
                                : kAudioUnitParameterUnit_Generic;
        check(node.unit == expectedUnit);
    }

    check([host.parameterFor(params.mode).valueStrings
        isEqualToArray:@[ @"Clean", @"Warm", @"Hot" ]]);

    // Each named group is a group of its own, its identifier its id path.
    check(tree.children.count == 5);
    auto* filter = static_cast<AUParameterGroup*>(tree.children[1]);
    check([filter isKindOfClass:[AUParameterGroup class]]);
    check([filter.identifier isEqualToString:@"Filter"]);
    check([filter.displayName isEqualToString:@"Filter"]);
    check(filter.children.count == 1);
    check([filter.children[0].identifier isEqualToString:@"Filter/Cutoff"]);
};

struct NestedTreeParams : ParameterGroup
{
    struct Osc : ParameterGroup
    {
        Osc()
            : ParameterGroup("Osc")
        {
            add(pitch);
        }

        FloatParam pitch {"Pitch"};
    };

    struct Voice : ParameterGroup
    {
        Voice()
            : ParameterGroup("Voice", {.id = "voice"})
        {
            add(osc, level, hidden);
        }

        Osc osc;
        FloatParam level {"Level"};
        FloatParam hidden {"Hidden", 0.f, 1.f, 0.f, {.automatable = false}};
    };

    NestedTreeParams() { add(gain, voice, pan); }

    FloatParam gain {"Gain"};
    Voice voice;
    FloatParam pan {"Pan"};
};

auto tNested = test("AUv3/nestedGroupsNestInTheTree") = []
{
    auto params = NestedTreeParams {};
    auto list = ParameterList {params};
    auto* tree = AUv3::makeParameterTree(list);

    // gain, Voice[Osc[pitch], level], pan; the hidden one is not the host's.
    check(tree.children.count == 3);
    check(tree.allParameters.count == 4);

    auto* voice = static_cast<AUParameterGroup*>(tree.children[1]);
    check([voice.identifier isEqualToString:@"voice"]);
    check([voice.displayName isEqualToString:@"Voice"]);
    check(voice.children.count == 2);

    auto* osc = static_cast<AUParameterGroup*>(voice.children[0]);
    check([osc.identifier isEqualToString:@"voice/Osc"]);
    check(osc.children.count == 1);
    check([osc.children[0].identifier isEqualToString:@"voice/Osc/Pitch"]);

    check([voice.children[1].identifier isEqualToString:@"voice/Level"]);
    check([tree.children[2].identifier isEqualToString:@"Pan"]);
};

auto tText = test("AUv3/textAndValuesGoThroughTheParameter") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;

    for (auto* param: std::initializer_list<Parameter*> {
             &params.gain, &params.filter.cutoff, &params.mode})
    {
        // A tree value is in the v2 info's space, 0..1 for the skewed cutoff.
        auto normalized = param == &params.filter.cutoff;
        auto inTree = [&](float plain)
        { return normalized ? param->toNormalized(plain) : plain; };

        auto* node = host.parameterFor(*param);
        auto plain = param->toPlain(0.4f);
        auto value = inTree(plain);
        auto expected = param->valueToText(plain);

        auto* text = [node stringFromValue:&value];
        check(toUtf8(text) == expected);
        check(near([node valueFromString:text],
                   inTree(param->textToValue(expected)),
                   1e-2));
    }

    // A tree write and a plugin move cross in that space too.
    auto& cutoff = params.filter.cutoff;
    host.parameterFor(cutoff).value = 0.3f;
    check(cutoff.getValue() == cutoff.toPlain(0.3f));

    params.gain.setValue(-3.f);
    check(toUtf8([host.parameterFor(params.gain) stringFromValue:nullptr])
          == params.gain.valueToText(-3.f));

    params.width.setValue(0.7f);
    check(near([host.parameterFor(params.width) valueFromString:@"nan"], 0.7f));
};

auto tTreeWrite = test("AUv3/aTreeWriteReachesThePluginAndTheNextBlock") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    fillRamp(host.inputs[0]);

    host.parameterFor(gain).value = -6.f;
    check(near(gain.getValue(), -6.f));

    check(host.render(maxBlock) == noErr);
    check(near(host.outputs[0].storage[0][20],
               host.inputs[0].storage[0][20] * gain.gain()));
};

auto tScheduled =
    test("AUv3/aScheduledParameterLandsBeforeTheBlockAndInTheTree") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto* node = host.parameterFor(gain);
    fillRamp(host.inputs[0]);

    host.unit.scheduleParameterBlock(
        AUEventSampleTimeImmediate, 0, node.address, -9.f);
    check(host.render(maxBlock) == noErr);
    check(near(gain.getValue(), -9.f));
    check(near(host.outputs[0].storage[0][1],
               host.inputs[0].storage[0][1] * gain.gain()));

    // The render thread wrote the plugin, and the tree learns it off that thread.
    check(pumpUntil([&] { return near(node.value, -9.f); }));

    auto events = EventList {};
    events.parameter(
        node.address, -3.f, static_cast<AUEventSampleTime>(host.sampleTime));
    check(host.renderEvents(maxBlock, events.head()) == noErr);
    check(near(gain.getValue(), -3.f));
};

auto tOffGrid = test("AUv3/aTreeWriteIsKeptAsTheTreeStoredIt") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;
    auto* mode = host.parameterFor(params.mode);
    auto* gain = host.parameterFor(params.gain);

    // An indexed parameter snaps in the tree itself, before the plugin sees it.
    mode.value = 1.4f;
    gain.value = -6.123f;
    check(mode.value == 1.f);
    check(params.mode.getIndex() == 1);

    check(host.render(maxBlock) == noErr);
    pumpFor(100);
    check(mode.value == 1.f);
    check(gain.value == -6.123f);
    check(params.mode.getIndex() == 1);
};

auto tContextName = test("AUv3/theContextNameReachesTheTrackInfo") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    check(!plugin.trackInfo().isValid);

    host.unit.contextName = @"Lead Vocal";
    check(plugin.trackInfoChanges == 1);
    check(plugin.trackInfo().isValid);
    check(plugin.trackInfo().name == "Lead Vocal");
    check([host.unit.contextName isEqualToString:@"Lead Vocal"]);

    host.unit.contextName = nil;
    check(plugin.trackInfoChanges == 2);
    check(plugin.trackInfo().isValid);
    check(plugin.trackInfo().name.empty());
};

auto tPluginMoves = test("AUv3/aValueThePluginMovesReachesTheTree") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto* node = host.parameterFor(gain);

    gain.setValue(-9.f);
    check(pumpUntil([&] { return near(node.value, -9.f); }));

    node.value = -4.f;
    check(host.render(maxBlock) == noErr);
    check(near(gain.getValue(), -4.f));
};

auto tBulkValues = test("AUv3/manyValuesChangedReachTheTreeAtOnce") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;
    auto* gain = host.parameterFor(params.gain);
    auto* mode = host.parameterFor(params.mode);

    // No tick in between: the call itself syncs the tree.
    params.gain.setValue(-14.f);
    params.mode.setValue(2.f);
    host.plugin().notifyHostParameterValuesChanged();
    check(near(gain.value, -14.f));
    check(mode.value == 2.f);

    // An AUAudioUnit has no dirty signal; marking the state changed is harmless.
    host.plugin().state.preset = "Edited";
    host.plugin().state.markChanged();
    check(host.render(maxBlock) == noErr);
};

auto tEditGate = test("AUv3/aHeldParameterDropsTheTreeWrite") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto* node = host.parameterFor(gain);
    auto& listener = *host.plugin().hostEditListener();

    listener.beginParameterEdit(0);
    gain.setValue(-20.f);
    listener.performParameterEdit(0, gain.getNormalized());
    check(near(node.value, -20.f));

    node.value = -3.f;
    check(near(gain.getValue(), -20.f));

    auto events = EventList {};
    events.parameter(
        node.address, -2.f, static_cast<AUEventSampleTime>(host.sampleTime));
    check(host.renderEvents(maxBlock, events.head()) == noErr);
    check(near(gain.getValue(), -20.f));

    // The dropped write is undone in the tree.
    check(pumpUntil([&] { return near(node.value, -20.f); }));

    listener.endParameterEdit(0);

    node.value = -5.f;
    check(near(gain.getValue(), -5.f));
};

auto tGestures = test("AUv3/gesturesReachAnAutomationObserver") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto* tree = host.unit.parameterTree;
    auto address = host.parameterFor(gain).address;

    struct Log
    {
        std::vector<AUParameterAutomationEventType> types;
        std::vector<AUValue> values;
        std::vector<AUParameterAddress> addresses;
    };

    auto log = Log {};
    auto* into = &log;
    auto& types = log.types;
    auto& values = log.values;
    auto& addresses = log.addresses;

    auto token =
        [tree tokenByAddingParameterAutomationObserver:^(
                  NSInteger count, const AUParameterAutomationEvent* events) {
          for (auto i = 0; i < count; ++i)
          {
              into->types.push_back(events[i].eventType);
              into->values.push_back(events[i].value);
              into->addresses.push_back(events[i].address);
          }
        }];

    auto& edits = *host.plugin().hostEditListener();
    edits.beginParameterEdit(0);
    gain.setValue(-15.f);
    edits.performParameterEdit(0, gain.getNormalized());
    edits.endParameterEdit(0);

    check(pumpUntil([&] { return types.size() >= 3; }));
    [tree removeParameterObserver:token];

    check(types.size() == 3);
    check(types[0] == AUParameterAutomationEventTypeTouch);
    check(types[1] == AUParameterAutomationEventTypeValue);
    check(types[2] == AUParameterAutomationEventTypeRelease);
    check(std::all_of(
        addresses.begin(), addresses.end(), [&](auto a) { return a == address; }));
    check(near(values[1], -15.f));
};

// The values each automation event carried, by address.
struct AutomationLog
{
    explicit AutomationLog(AUParameterTree* treeToUse)
        : tree(treeToUse)
    {
        auto* into = &events;
        token = [tree tokenByAddingParameterAutomationObserver:^(
                          NSInteger count, const AUParameterAutomationEvent* list) {
          for (auto i = 0; i < count; ++i)
              into->push_back(list[i]);
        }];
    }

    ~AutomationLog() { [tree removeParameterObserver:token]; }

    AutomationLog(const AutomationLog&) = delete;
    AutomationLog& operator=(const AutomationLog&) = delete;

    int countFor(AUParameterAddress address) const
    {
        return static_cast<int>(std::ranges::count_if(
            events, [&](const auto& event) { return event.address == address; }));
    }

    AUParameterTree* tree = nil;
    AUParameterObserverToken token = nullptr;
    std::vector<AUParameterAutomationEvent> events;
};

// Under IdScheme::TamberPlug a value the plugin moves on its own reaches no
// automation observer (PluginMoveReports::GesturesOnly), though a host reading
// the tree has it; a bulk notification and a gesture still reach one.
auto tPlugMovesUnobserved =
    test("AUv3/aTamberPlugPortsPluginSideMoveReachesNoObserver") = []
{
    auto host = UnitHost<GainPlugin>(
        *TamberPlugFixtures::plugDescriptionFor(FourCC("Pgan").toUint32()));
    auto& gain = host.plugin().params.gain;
    auto* node = host.parameterFor(gain);
    auto log = AutomationLog {host.unit.parameterTree};

    gain.setValue(-9.f);
    pumpFor(150);
    check(log.events.empty());
    check(near(node.value, -9.f));

    host.plugin().notifyHostParameterValuesChanged();
    check(pumpUntil([&] { return log.countFor(node.address) == 1; }));
    check(!log.events.empty() && near(log.events.back().value, -9.f));

    auto& edits = *host.plugin().hostEditListener();
    edits.beginParameterEdit(0);
    gain.setValue(-15.f);
    edits.performParameterEdit(0, gain.getNormalized());
    edits.endParameterEdit(0);
    check(pumpUntil([&] { return log.countFor(node.address) == 4; }));
    check(!log.events.empty() && near(log.events.back().value, -15.f));
};

// A load from a worker is the host's news all the same: the next tick carries
// it into the tree.
auto tPlugLoadObserved = test("AUv3/aTamberPlugPortsLoadFromAWorkerReachesTheTree") = []
{
    const auto& description =
        *TamberPlugFixtures::plugDescriptionFor(FourCC("Pgan").toUint32());
    auto source = UnitHost<GainPlugin>(description);
    source.plugin().params.gain.setValue(-12.f);
    auto* state = source.unit.fullStateForDocument;

    auto target = UnitHost<GainPlugin>(description);
    auto* node = target.parameterFor(target.plugin().params.gain);
    auto log = AutomationLog {target.unit.parameterTree};

    auto* unit = target.unit;
    auto loader =
        eacp::Threads::Thread([&] { unit.fullStateForDocument = state; });
    loader.join();

    check(pumpUntil([&] { return log.countFor(node.address) == 1; }));
    check(!log.events.empty() && near(log.events.back().value, -12.f));
};

// A parameter's own reportsPluginMoves, or its group's, overrides the scheme's
// either way.
auto tMoveReportChoices = test("AUv3/aParametersMoveReportChoiceOverridesTheSchemes") = []
{
    for (auto code: {FourCC("Nmov"), FourCC("Pmov")})
    {
        const auto* description =
            TamberPlugFixtures::plugDescriptionFor(code.toUint32());
        auto native = description->idScheme == IdScheme::Native;
        auto host = UnitHost<MoveReportPlugin>(*description);
        auto& p = host.plugin().params;
        auto log = AutomationLog {host.unit.parameterTree};

        for (auto* param:
             {&p.plain, &p.reported, &p.unreported, &p.quiet.muted, &p.quiet.loud})
            param->setValue(0.5f);

        auto expected = native ? 3u : 2u;
        check(pumpUntil([&] { return log.events.size() >= expected; }));
        pumpFor(150);
        check(log.events.size() == expected);

        auto observed = [&](const FloatParam& param)
        { return log.countFor(host.parameterFor(param).address) == 1; };

        check(observed(p.plain) == native);
        check(observed(p.reported));
        check(!observed(p.unreported));
        check(!observed(p.quiet.muted));
        check(observed(p.quiet.loud));
    }
};

auto tStateForms = test("AUv3/fullStateIsAPresetAndTheDocumentsASession") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    source.plugin().state.preset = "Saved";
    source.plugin().state.markChanged();
    pumpUntil([&] { return source.plugin().isStateSnapshotCurrent(); });

    auto* preset = source.unit.fullState;
    auto expected = descriptionFor("Gain");
    check([preset[@"type"] unsignedIntValue] == expected.componentType);
    check([preset[@"subtype"] unsignedIntValue] == FourCC("Gain").toUint32());
    check([preset[@"manufacturer"] unsignedIntValue] == FourCC("MaSo").toUint32());
    // The saved-state format's version, which the AudioUnitSDK reads only at 0.
    check([preset[@"version"] isKindOfClass:[NSNumber class]]);
    check([preset[@"version"] intValue] == 0);
    check([source.unit.fullStateForDocument[@"version"] intValue] == 0);
    check([preset[@"MakeASoundState"] isKindOfClass:[NSData class]]);

    auto target = UnitHost<GainPlugin>("Gain");
    auto& params = target.plugin().params;
    params.width.setValue(0.3f);
    target.unit.fullState = preset;

    check(near(params.gain.getValue(), -12.f));
    check(near(params.filter.cutoff.getValue(), 440.f, 1e-2));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());
    check(pumpUntil([&] { return target.plugin().state.preset == "Saved"; }));

    // A preset carries no session-only parameter.
    check(near(params.width.getValue(), 0.3f));

    // The tree follows the load at once.
    check(near(target.parameterFor(params.gain).value, -12.f));
    check(near(target.parameterFor(params.mode).value, 2.f));

    target.unit.fullStateForDocument = source.unit.fullStateForDocument;
    check(near(params.width.getValue(), 0.9f));
    check(near(target.parameterFor(params.width).value, 0.9f));
};

auto tStateInserted = test("AUv3/aParameterInsertedMidListKeepsTheOthers") = []
{
    auto source = UnitHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    auto* document = source.unit.fullStateForDocument;

    auto newer = ScopedStandIn<NewerGainPlugin>(Module::gainStandIn);
    auto target = UnitHost<NewerGainPlugin>("Gain");
    target.unit.fullStateForDocument = document;

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(near(params.drive.getValue(), 0.25f));
    check(near(params.filter.cutoff.getValue(), 440.f, 1e-2));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());
    check(near(target.parameterFor(params.drive).value, 0.25f));
};

auto tStateOtherSubtype = test("AUv3/anotherComponentsStateIsRefused") = []
{
    auto gain = UnitHost<GainPlugin>("Gain");
    auto* state = gain.unit.fullStateForDocument;

    auto echo = UnitHost<SynthPlugin>("Echo");
    echo.plugin().params.level.setValue(0.8f);
    echo.unit.fullStateForDocument = state;
    check(near(echo.plugin().params.level.getValue(), 0.8f));

    echo.unit.fullState = @{@"MakeASoundState" : @42};
    check(near(echo.plugin().params.level.getValue(), 0.8f));
};

auto tSaveOffThread =
    test("AUv3/aSaveFromAWorkerReturnsWhileTheMainThreadSpins") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    host.plugin().params.gain.setValue(-6.f);

    auto* unit = host.unit;
    auto* state = static_cast<NSDictionary<NSString*, id>*>(nil);
    auto done = std::atomic<bool> {false};

    auto saver = eacp::Threads::Thread(
        [&]
        {
            state = unit.fullStateForDocument;
            done = true;
        });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (!done && std::chrono::steady_clock::now() < deadline)
        eacp::Threads::yieldCurrentThread();

    check(done.load());
    saver.join();
    check(state != nil);

    auto target = UnitHost<GainPlugin>("Gain");
    target.unit.fullStateForDocument = state;
    check(near(target.plugin().params.gain.getValue(), -6.f));
};

// A JUCE build's state, as its AUv3 saves one: the base class's dictionary plus
// jucePluginState, here over the codes `ours` carries.

using JuceFixtures::FixturePlugin;

NSDictionary<NSString*, id>* juceFullState(NSDictionary<NSString*, id>* ours)
{
    auto* state = [NSMutableDictionary<NSString*, id> dictionaryWithDictionary:ours];
    [state removeObjectForKey:@"MakeASoundState"];

    auto bytes = JuceFixtures::blob();
    state[@"jucePluginState"] = [NSData dataWithBytes:bytes.data()
                                               length:bytes.size()];
    return state;
}

auto tJuceState = test("AUv3/aJuceStateLoadsThroughThePluginsReader") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto* juce = juceFullState(source.unit.fullStateForDocument);

    auto target = UnitHost<FixturePlugin>("Gain");
    target.unit.fullStateForDocument = juce;

    auto& plugin = target.plugin();
    check(plugin.legacyLoads == 1);
    check(plugin.origin == ForeignOrigin::JuceAUv3);
    check(plugin.context == StateContext::Session);
    check(JuceFixtures::holdsFixtureValues(plugin.params));

    // The tree follows the load at once, the skewed cutoff normalized.
    check(near(target.parameterFor(plugin.params.cutoff).value,
               JuceFixtures::cutoffRange.toNormalized(440.f),
               1e-5));
    check(near(target.parameterFor(plugin.params.mode).value, 2.f));

    // The next save is the native document, and it loads as one.
    auto* saved = target.unit.fullStateForDocument;
    check([saved[@"MakeASoundState"] isKindOfClass:[NSData class]]);
    check(saved[@"jucePluginState"] == nil);

    auto again = UnitHost<FixturePlugin>("Gain");
    again.unit.fullStateForDocument = saved;
    check(again.plugin().legacyLoads == 0);
    check(JuceFixtures::holdsFixtureValues(again.plugin().params));

    // fullState is a preset, for JUCE's state as for ours.
    auto preset = UnitHost<FixturePlugin>("Gain");
    preset.unit.fullState = juce;
    check(preset.plugin().context == StateContext::Preset);
    check(JuceFixtures::holdsFixtureValues(preset.plugin().params));
};

auto tJuceRefused = test("AUv3/aJuceStateThePluginRefusesMovesNothing") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto* juce = juceFullState(source.unit.fullStateForDocument);

    auto target = UnitHost<FixturePlugin>("Gain");
    target.plugin().refuse = true;
    target.unit.fullStateForDocument = juce;
    check(target.plugin().legacyLoads == 1);
    check(JuceFixtures::holdsDefaults(target.plugin().params));
    check(near(target.parameterFor(target.plugin().params.cutoff).value,
               JuceFixtures::cutoffRange.toNormalized(1000.f),
               1e-5));

    // Another component's codes never reach a plugin.
    auto echo = UnitHost<SynthPlugin>("Echo");
    echo.plugin().params.level.setValue(0.8f);
    echo.unit.fullStateForDocument = juce;
    check(near(echo.plugin().params.level.getValue(), 0.8f));

    // Nor does an empty one.
    auto* empty = [NSMutableDictionary<NSString*, id> dictionaryWithDictionary:juce];
    empty[@"jucePluginState"] = [NSData data];
    auto other = UnitHost<FixturePlugin>("Gain");
    other.unit.fullStateForDocument = empty;
    check(other.plugin().legacyLoads == 0);
};

// A Tamber Plug build's AU v2 ClassInfo, which a Mac host hands the AUv3 standing
// in for it, here over the codes `ours` carries.
NSDictionary<NSString*, id>* plugFullState(NSDictionary<NSString*, id>* ours,
                                           std::string_view fixture)
{
    auto* xml = [NSData dataWithBytes:fixture.data() length:fixture.size()];
    NSDictionary* parsed = [NSPropertyListSerialization propertyListWithData:xml
                                                                     options:0
                                                                      format:nil
                                                                       error:nil];
    auto* state = [NSMutableDictionary<NSString*, id> dictionaryWithDictionary:parsed];

    for (NSString* key in @[ @"type", @"subtype", @"manufacturer" ])
        state[key] = ours[key];

    return state;
}

auto tPlugState = test("AUv3/aTamberPlugClassInfoLoadsThroughThePluginsReader") = []
{
    using TamberPlugFixtures::SVFPort;

    auto standIn = ScopedStandIn<SVFPort>(Module::gainStandIn);
    auto source = UnitHost<SVFPort>("Gain");
    auto* plug = plugFullState(source.unit.fullStateForDocument,
                               TamberPlugFixtures::svfClassInfo);

    auto target = UnitHost<SVFPort>("Gain");
    target.unit.fullStateForDocument = plug;

    auto& plugin = target.plugin();
    check(plugin.legacyLoads == 1);
    check(plugin.origin == ForeignOrigin::TamberPlugAU);
    check(plugin.context == StateContext::Session);
    check(TamberPlugFixtures::holdsSVFValues(plugin.params));
    check(near(target.parameterFor(plugin.params.highPass.cutoff).value, 0.4f));

    auto* saved = target.unit.fullStateForDocument;
    check([saved[@"MakeASoundState"] isKindOfClass:[NSData class]]);
    check(saved[@"TamberPlugState"] == nil);

    // Another component's codes never reach a plugin.
    auto echo = UnitHost<SynthPlugin>("Echo");
    echo.plugin().params.level.setValue(0.8f);
    echo.unit.fullStateForDocument = plug;
    check(near(echo.plugin().params.level.getValue(), 0.8f));
};

auto tJuceOffThread = test("AUv3/aJuceStateFromAWorkerLoadsOnTheMessageThread") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto source = UnitHost<FixturePlugin>("Gain");
    auto* juce = juceFullState(source.unit.fullStateForDocument);

    auto target = UnitHost<FixturePlugin>("Gain");
    auto* unit = target.unit;
    auto loader =
        eacp::Threads::Thread([&] { unit.fullStateForDocument = juce; });
    loader.join();

    check(target.plugin().legacyLoads == 0);
    check(pumpUntil([&] { return target.plugin().legacyLoads == 1; }));
    check(JuceFixtures::holdsFixtureValues(target.plugin().params));
    check(near(target.parameterFor(target.plugin().params.cutoff).value,
               JuceFixtures::cutoffRange.toNormalized(440.f),
               1e-5));
};

auto tNotes = test("AUv3/notesReachTheInstrumentAtTheirOffsets") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    scheduleMidi(host, 10, {0x82, 64, 64});
    scheduleMidi(host, 5, {0x92, 64, 96});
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

    auto events = EventList {};
    auto start = static_cast<AUEventSampleTime>(host.sampleTime);
    events.midi(start + 7, {0xB1, 123, 0});
    events.midi(start - 20, {0x90, 60, 100});
    events.midi(AUEventSampleTimeImmediate + 3, {0xE0, 0, 96});
    check(host.renderEvents(maxBlock, events.head()) == noErr);

    check(plugin.numEvents == 3);
    check(plugin.events[0].isNoteOn() && plugin.events[0].sampleOffset == 0);
    check(plugin.events[1].isPitchBend() && plugin.events[1].sampleOffset == 3);
    check(near(plugin.events[1].asPitchBend()->value, 0.5));
    check(plugin.events[2].asControlChange()->controller == 123);
    check(plugin.events[2].sampleOffset == 7);
};

auto tSysEx = test("AUv3/sysExArrivesWhole") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    scheduleMidi(host, 2, {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7});
    check(host.render(maxBlock) == noErr);

    check(host.plugin().numEvents == 1);
    const auto* sysEx = host.plugin().events[0].asSysEx();
    check(sysEx != nullptr && sysEx->size == 6);
    check(sysEx->data[1] == 0x7E && sysEx->data[5] == 0xF7);

    check(host.sent.size() == 1);
    check(host.sent[0].is({0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7}));
};

// Past MIDI::SysEx::inlineBytes: into the input bus's arena, and out through the
// MIDI output block whole.
auto tLongSysEx = test("AUv3/aLongSysExArrivesWholeAndLeavesWhole") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");
    auto bytes = std::vector<uint8_t>(48);

    for (auto i = 0; i < static_cast<int>(bytes.size()); ++i)
        bytes[static_cast<size_t>(i)] = static_cast<uint8_t>(i);

    bytes.front() = 0xF0;
    bytes.back() = 0xF7;

    host.unit.scheduleMIDIEventBlock(static_cast<AUEventSampleTime>(host.sampleTime)
                                         + 2,
                                     0,
                                     static_cast<NSInteger>(bytes.size()),
                                     bytes.data());
    check(host.render(maxBlock) == noErr);

    check(host.plugin().numEvents == 1);
    const auto* sysEx = host.plugin().events[0].asSysEx();
    check(sysEx != nullptr && sysEx->size == 48 && !sysEx->isInline());
    check(sysEx != nullptr
          && std::equal(bytes.begin(), bytes.end(), sysEx->begin()));

    check(host.sent.size() == 1 && host.sent[0].length == 48
          && std::equal(bytes.begin(), bytes.end(), host.sent[0].bytes.begin()));
};

auto tMidiOut =
    test("AUv3/echoedEventsLeaveThroughTheMidiOutputBlockAtTheirOffsets") = []
{
    auto host = UnitHost<SynthPlugin>("Echo");

    scheduleMidi(host, 5, {0x92, 64, 96});
    scheduleMidi(host, 10, {0x82, 64, 64});
    scheduleMidi(host, 12, {0xB3, 123, 0});
    check(host.render(maxBlock) == noErr);

    check(host.sent.size() == 3);
    check(host.sent[0].bus == 0 && host.sent[0].offset == 5);
    check(host.sent[0].is({0x92, 64, 96}));
    check(host.sent[1].offset == 10 && host.sent[1].is({0x82, 64, 64}));
    check(host.sent[2].offset == 12 && host.sent[2].is({0xB3, 123, 0}));

    check(host.render(maxBlock) == noErr);
    check(host.sent.size() == 3);
};

auto tNoMidiBlock = test("AUv3/noMidiOutputBlockNoCrash") = []
{
    auto host = UnitHost<SynthPlugin>("Echo", Start::Open);
    host.collectMidi = false;
    check(host.allocate());

    scheduleMidi(host, 0, {0x90, 60, 100});
    check(host.render(maxBlock) == noErr);
    check(host.plugin().numEvents == 1);
    check(host.sent.empty());
};

auto tReset = test("AUv3/resetSilencesAHeldNote") = []
{
    auto holding = ScopedStandIn<HoldingSynth>(Module::echoStandIn);
    auto host = UnitHost<HoldingSynth>("Echo");

    scheduleMidi(host, 0, {0x90, 60, 100});
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][maxBlock - 1] == 1.f);

    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][0] == 1.f);

    auto resets = host.plugin().resets;
    [host.unit reset];
    check(host.render(maxBlock) == noErr);

    check(host.plugin().resets == resets + 1);
    check(host.outputs[0].storage[0][0] == 0.f);
    check(host.outputs[0].storage[1][maxBlock - 1] == 0.f);
};

auto tResetFirst = test("AUv3/aResetBeforeAnyRenderIsHarmless") = []
{
    auto holding = ScopedStandIn<HoldingSynth>(Module::echoStandIn);
    auto host = UnitHost<HoldingSynth>("Echo");

    [host.unit reset];
    host.outputs[0].fill(-1.f);
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][0] == 0.f);

    scheduleMidi(host, 0, {0x90, 60, 100});
    check(host.render(maxBlock) == noErr);
    check(host.outputs[0].storage[0][0] == 1.f);
};

auto tLatency = test("AUv3/aLatencyChangeIsObservedOnceTheHostHasABaseline") = []
{
    auto latency = ScopedStandIn<LatencyPlugin>(Module::gainStandIn);
    auto host = UnitHost<LatencyPlugin>("Gain");
    auto& plugin = host.plugin();
    auto observed = ScopedKeyObserver(host.unit, @"latency");

    plugin.params.latency.setValue(480.f);
    plugin.announceLatency();
    check(observed.count() == 0);

    check(near(host.unit.latency, 480.0 / sampleRate));

    plugin.params.latency.setValue(240.f);
    plugin.announceLatency();
    check(observed.count() == 1);

    plugin.announceLatency();
    check(observed.count() == 1);

    auto& edits = *plugin.hostEditListener();
    edits.beginParameterEdit(0);
    plugin.params.latency.setValue(96.f);
    edits.performParameterEdit(0, plugin.params.latency.getNormalized());
    edits.endParameterEdit(0);
    check(observed.count() == 2);

    host.parameterFor(plugin.params.latency).value = 128.f;
    check(observed.count() == 3);
    check(near(host.unit.latency, 128.0 / sampleRate));

    auto other = UnitHost<LatencyPlugin>("Gain");
    other.plugin().params.latency.setValue(700.f);
    host.unit.fullStateForDocument = other.unit.fullStateForDocument;
    check(observed.count() == 4);
    check(near(host.unit.latency, 700.0 / sampleRate));

    plugin.tail = 4800;
    check(near(host.unit.tailTime, 0.1));
    plugin.tail = Plugin::infiniteTail;
    check(std::isinf(host.unit.tailTime) && host.unit.tailTime > 0.0);
};

auto tTreeRebuilt = test("AUv3/parameterInfoChangedRebuildsTheTree") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto observed = ScopedKeyObserver(host.unit, @"parameterTree");
    auto* before = host.unit.parameterTree;
    auto* oldGain = host.parameterFor(host.plugin().params.gain);

    host.plugin().notifyHostParameterInfoChanged();
    check(observed.count() == 1);

    auto* after = host.unit.parameterTree;
    check(after != before);
    check(after.allParameters.count == before.allParameters.count);

    // The old tree is cut loose: a write there reaches nothing.
    oldGain.value = -30.f;
    check(near(host.plugin().params.gain.getValue(), 0.f));

    host.parameterFor(host.plugin().params.gain).value = -30.f;
    check(near(host.plugin().params.gain.getValue(), -30.f));
};

auto tBypassAnswered = test("AUv3/bypassFollowsTheBypassParameter") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& bypass = host.plugin().params.bypass;

    check(!host.unit.shouldBypassEffect);
    bypass.setValue(1.f);
    check(host.unit.shouldBypassEffect);
    bypass.setValue(0.f);
    check(!host.unit.shouldBypassEffect);

    auto echo = UnitHost<SynthPlugin>("Echo");
    echo.unit.shouldBypassEffect = YES;
    check(!echo.unit.shouldBypassEffect);
};

auto tBypassWrites = test("AUv3/writingBypassMovesTheParameterAndTheTree") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;
    auto* node = host.parameterFor(params.bypass);
    auto observed = ScopedKeyObserver(host.unit, @"shouldBypassEffect");

    host.unit.shouldBypassEffect = YES;
    check(params.bypass.isOn());
    check(node.value == 1.f);
    check(observed.count() == 1);

    check(host.render(maxBlock) == noErr);
    check(params.bypass.isOn());

    host.unit.shouldBypassEffect = NO;
    check(!params.bypass.isOn());
    check(node.value == 0.f);

    // A tree write that flips it, and an editor edit, are observed too.
    node.value = 1.f;
    check(observed.count() == 3);
    node.value = 1.f;
    host.parameterFor(params.gain).value = -6.f;
    check(observed.count() == 3);

    auto& edits = *host.plugin().hostEditListener();
    auto index = host.plugin().parameters().indexOf(&params.bypass);
    edits.beginParameterEdit(index);
    params.bypass.setValue(0.f);
    edits.performParameterEdit(index, params.bypass.getNormalized());
    edits.endParameterEdit(index);
    check(observed.count() == 4);
    check(!host.unit.shouldBypassEffect);
};

auto tBypassHeld = test("AUv3/aHeldBypassDropsTheWriteAndMirrorsItBack") = []
{
    auto host = UnitHost<GainPlugin>("Gain");
    auto& bypass = host.plugin().params.bypass;
    auto* node = host.parameterFor(bypass);
    auto& edits = *host.plugin().hostEditListener();
    auto index = host.plugin().parameters().indexOf(&bypass);

    edits.beginParameterEdit(index);
    host.unit.shouldBypassEffect = YES;
    check(!bypass.isOn());
    check(!host.unit.shouldBypassEffect);
    check(node.value == 0.f);

    edits.endParameterEdit(index);

    host.unit.shouldBypassEffect = YES;
    check(bypass.isOn());
};

// An effect with no bypass parameter answers shouldBypassEffect through the one
// the wrapper adds, and the host's bypass reaches the audio.
auto tAddedBypass = test("AUv3/theWrappersBypassAnswersShouldBypassEffect") = []
{
    auto standIn = ScopedStandIn<UnbypassedGainPlugin>(Module::gainStandIn);
    auto host = UnitHost<UnbypassedGainPlugin>("Gain");
    const auto& list = host.plugin().parameters();
    auto index = list.bypassIndex();

    check(index >= 0 && list.entry(index).id == "__bypass");
    check(!host.unit.shouldBypassEffect);

    host.plugin().params.gain.setValue(6.f);
    host.inputs[0].fill(0.5f);

    host.unit.shouldBypassEffect = YES;
    check(host.unit.shouldBypassEffect);
    check(list[index].getValue() == 1.f);

    // Past the 480-sample crossfade.
    for (auto b = 0; b < 10; ++b)
        host.render(blockSize);

    check(host.renderedSample(0, 0) == 0.5f);
    check(host.renderedSample(1, blockSize - 1) == 0.5f);

    host.unit.shouldBypassEffect = NO;
    check(list[index].getValue() == 0.f);
};

// A JUCE port under its JUCE build's ids (JucePort.h), a unit over its own
// description.

using JucePort::PortPlugin;

const PluginDescription& juceDescription()
{
    return JucePort::description(IdScheme::JUCE);
}

auto tPortTree = test("AUv3/aJucePortsTreeIsJuces") = []
{
    auto host = UnitHost<PortPlugin>(juceDescription());
    auto& p = host.plugin().params;
    auto* tree = host.unit.parameterTree;

    check(host.unit.componentDescription.componentType
          == kAudioUnitType_MusicEffect);

    // Every parameter but the added bypass, the non-automatable one included,
    // each at JUCE's 64-bit address under its bare key.
    check(tree.allParameters.count == 6);
    check([tree parameterWithAddress:juceVst3BypassId] == nil);

    for (const auto& ids: JucePort::juceIds)
    {
        auto* node = [tree parameterWithAddress:ids.address];
        check(node != nil);
        check(toUtf8(node.identifier) == ids.id);
    }

    auto* cutoff = host.parameterFor(p.cutoff);
    check(cutoff.address == 1052795674147ull);
    check(cutoff.minValue == 0.f && cutoff.maxValue == 1.f);
    check(cutoff.unit == kAudioUnitParameterUnit_Generic);
    check((cutoff.flags & kAudioUnitParameterFlag_CanRamp) != 0);
    check((cutoff.flags & kAudioUnitParameterFlag_IsHighResolution) != 0);
    check((cutoff.flags & kAudioUnitParameterFlag_NonRealTime) == 0);
    check(cutoff.valueStrings == nil);
    check(near(cutoff.value, 0.404752135, 1e-6));

    auto* voices = host.parameterFor(p.voices);
    check(voices.maxValue == 1.f && voices.unit == kAudioUnitParameterUnit_Generic);
    check(near(voices.value, 0.466666669, 1e-6));

    auto* mode = host.parameterFor(p.mode);
    check(mode.maxValue == 2.f && mode.unit == kAudioUnitParameterUnit_Indexed);
    check([mode.valueStrings isEqualToArray:@[ @"Clean", @"Warm", @"Hot" ]]);
    check(mode.value == 1.f);

    auto* enabled = host.parameterFor(p.enabled);
    check(enabled.maxValue == 1.f
          && enabled.unit == kAudioUnitParameterUnit_Boolean);
    check(enabled.valueStrings.count == 2);

    auto* quality = host.parameterFor(p.quality);
    check((quality.flags & kAudioUnitParameterFlag_NonRealTime) != 0);

    // A group is named by its own id, as JUCE's tree names it.
    auto* env = static_cast<AUParameterGroup*>(tree.children[4]);
    check([env isKindOfClass:[AUParameterGroup class]]);
    check([env.identifier isEqualToString:@"env"]);
    check([env.children[0].identifier isEqualToString:@"attack"]);
    check(static_cast<AUParameter*>(env.children[0]).address == 1031671269632ull);
};

auto tPortSeed = test("AUv3/aJuceTreeIsSeededWithTheNormalizedDefault") = []
{
    // JUCE sets each AUParameter's first value to the normalized default, not
    // the current value in the host's space; seen with no value provider.
    auto params = JucePort::PortParams {};
    params.cutoff.setValue(5000.f);
    params.enabled.setValue(0.f);

    auto list = ParameterList {params, policyFor(IdScheme::JUCE, {}).parameters};
    auto* tree = AUv3::makeParameterTree(
        list, AU::ParameterSpace(IdScheme::JUCE, JuceSettings {}));
    auto* cutoff = [tree parameterWithAddress:1052795674147ull];
    auto* enabled = [tree parameterWithAddress:108379842206215ull];

    check(near(cutoff.value, 0.404752135, 1e-6));
    check(enabled.value == 1.f);

    // MakeASound's tree starts at the current value.
    auto native = ParameterList {params};
    auto* nativeTree = AUv3::makeParameterTree(native);
    auto* nativeEnabled =
        [nativeTree parameterWithAddress:native.entry(2).address];
    check(nativeEnabled.value == 0.f);
};

auto tPortEvents = test("AUv3/aJucePortsEventsAndTreeFindThe64BitAddress") = []
{
    auto host = UnitHost<PortPlugin>(juceDescription());
    auto& p = host.plugin().params;
    auto now = static_cast<AUEventSampleTime>(host.sampleTime);

    auto events = EventList {};
    events.parameter(1052795674147ull, 0.25f, now);
    events.parameter(113445321ull, 2.f, now);
    events.parameter(1031671269632ull, p.env.attack.toNormalized(0.5f), now);
    check(host.renderEvents(maxBlock, events.head()) == noErr);

    check(near(p.cutoff.getValue(), p.cutoff.toPlain(0.25f), 1e-2));
    check(p.mode.getIndex() == 2);
    check(near(p.env.attack.getValue(), 0.5f, 1e-4));

    // An address no parameter has, 32 bits of a real one included, moves nothing.
    events.clear();
    events.parameter(1052795674147ull & 0xffffffffu, 0.9f, now);
    check(host.renderEvents(maxBlock, events.head()) == noErr);
    check(near(p.cutoff.getValue(), p.cutoff.toPlain(0.25f), 1e-2));

    // A tree write, a plugin move and the text, in JUCE's space.
    host.parameterFor(p.voices).value = 1.f;
    check(near(p.voices.getValue(), 16.f));

    p.enabled.setValue(0.f);
    check(pumpUntil([&] { return host.parameterFor(p.enabled).value == 0.f; }));

    auto two = AUValue {2.f};
    check(toUtf8([host.parameterFor(p.mode) stringFromValue:&two]) == "Hot");
    check([host.parameterFor(p.mode) valueFromString:@"Warm"] == 1.f);
};

auto tPortBypass = test("AUv3/aJucePortsAddedBypassIsShouldBypassEffectAlone") = []
{
    auto host = UnitHost<PortPlugin>(juceDescription());
    auto& plugin = host.plugin();

    check(!host.unit.shouldBypassEffect);
    host.unit.shouldBypassEffect = YES;
    check(host.unit.shouldBypassEffect);
    check(JuceFixtures::addedBypassOf(plugin) == 1.f);
    check([host.unit.parameterTree parameterWithAddress:juceVst3BypassId] == nil);

    host.unit.shouldBypassEffect = NO;
    check(JuceFixtures::addedBypassOf(plugin) == 0.f);
};

auto tPortLegacy = test("AUv3/aJucePortWithLegacyIdsIsAddressedByIndex") = []
{
    auto host =
        UnitHost<PortPlugin>(JucePort::description(IdScheme::JUCELegacyIndex));
    auto& p = host.plugin().params;
    auto* tree = host.unit.parameterTree;

    check(tree.allParameters.count == 6);

    for (NSUInteger i = 0; i < tree.allParameters.count; ++i)
        check(tree.allParameters[i].address == i);

    check([host.parameterFor(p.cutoff).identifier isEqualToString:@"cutoff"]);

    // The AUv3 keeps its value strings under legacy ids, as JUCE's does.
    check(host.parameterFor(p.mode).valueStrings.count == 3);

    auto events = EventList {};
    events.parameter(1, 2.f, static_cast<AUEventSampleTime>(host.sampleTime));
    check(host.renderEvents(maxBlock, events.head()) == noErr);
    check(p.mode.getIndex() == 2);
};

auto tPortJuceState = test("AUv3/aJuceStateRestoresIntoAJucePort") = []
{
    auto source = UnitHost<PortPlugin>(juceDescription());
    auto* juce = juceFullState(source.unit.fullStateForDocument);

    auto target = UnitHost<PortPlugin>(juceDescription());
    target.unit.fullStateForDocument = juce;

    auto& p = target.plugin().params;
    check(target.plugin().legacyLoads == 1);
    check(near(p.cutoff.getValue(), 440.f, 1e-2));
    check(p.mode.getIndex() == 2);
    check(!p.enabled.isOn());
    check(near(p.voices.getValue(), 5.f));
    check(near(p.env.attack.getValue(), 0.25f));

    // The tree, in JUCE's space.
    check(near(target.parameterFor(p.cutoff).value,
               p.cutoff.toNormalized(440.f),
               1e-5));
    check(target.parameterFor(p.mode).value == 2.f);
};

// A Tamber Plug port (IdScheme::TamberPlug): the tree has every exposed
// parameter at its index, under its id path, but not the added bypass, which
// shouldBypassEffect drives.
auto tPlugTree = test("AUv3/aTamberPlugPortsTreeLeavesTheBypassOut") = []
{
    using TamberPlugFixtures::SVFPort;

    auto host = UnitHost<SVFPort>(*TamberPlugFixtures::plugDescriptionFor(
        FourCC("Psvf").toUint32()));
    auto* tree = host.unit.parameterTree;
    const auto& list = host.plugin().parameters();

    check(tree.allParameters.count
          == static_cast<NSUInteger>(TamberPlugFixtures::svfParameterCount));
    check([tree parameterWithAddress:4].identifier != nil);
    check([[tree parameterWithAddress:4].identifier isEqualToString:@"BP/Cutoff"]);
    check([tree parameterWithAddress:list.entry(list.bypassIndex()).hostId] == nil);

    host.unit.shouldBypassEffect = YES;
    check(host.unit.shouldBypassEffect);
    check(list[list.bypassIndex()].getValue() == 1.f);
};

// A port with no reader takes Plug's state from a worker as its own: the
// parameters at once, so a save then carries them, and a write the host makes
// before the rest of the load runs stands.
auto tPlugAsNativeOffThread =
    test("AUv3/aTamberPlugStateFromAWorkerSetsTheParametersAtOnce") = []
{
    using TamberPlugFixtures::PlainSVFPort;

    const auto& description =
        *TamberPlugFixtures::plugDescriptionFor(FourCC("Pnsv").toUint32());
    auto source = UnitHost<PlainSVFPort>(description);
    auto* plug = plugFullState(source.unit.fullStateForDocument,
                               TamberPlugFixtures::svfClassInfo);

    auto target = UnitHost<PlainSVFPort>(description);
    auto& params = target.plugin().params;
    auto* unit = target.unit;
    eacp::Threads::Thread([&] { unit.fullStateForDocument = plug; }).join();

    check(TamberPlugFixtures::holdsSVFValues(params));
    check(near(target.parameterFor(params.highPass.cutoff).value, 0.4f));

    auto* saved = static_cast<NSDictionary<NSString*, id>*>(nil);
    eacp::Threads::Thread([&] { saved = unit.fullStateForDocument; }).join();
    check([saved[@"MakeASoundState"] isKindOfClass:[NSData class]]);

    auto again = UnitHost<PlainSVFPort>(description);
    again.unit.fullStateForDocument = saved;
    check(TamberPlugFixtures::holdsSVFValues(again.plugin().params));

    target.parameterFor(params.highPass.cutoff).value = 0.9f;
    pumpFor(150);
    check(near(params.highPass.cutoff.get(), 0.9f));
    check(near(target.parameterFor(params.highPass.cutoff).value, 0.9f));
};

// AutomationPlugin under the Gain entry's codes, rendering through the internal
// block with the events a slice carries.
struct AutomationUnit
{
    AUParameterAddress address(const Parameter& param) const
    {
        return host.parameterFor(param).address;
    }

    AUEventSampleTime at(int offset) const
    {
        return static_cast<AUEventSampleTime>(host.sampleTime) + offset;
    }

    AUAudioUnitStatus render(AUAudioFrameCount frames = maxBlock)
    {
        auto status = host.renderEvents(frames, events.head());
        events.clear();
        return status;
    }

    const ParameterChange& change(int i) { return host.plugin().changes[i]; }

    ScopedStandIn<AutomationPlugin> standIn {Module::gainStandIn};
    UnitHost<AutomationPlugin> host {"Gain"};
    AutomationParams& params = host.plugin().params;
    EventList events;
};

bool isStep(const ParameterChange& change, int index, int offset, float value)
{
    return change.index == index && change.sampleOffset == offset
           && change.rampSamples == 0 && near(change.value, value);
}

auto tEventOffsets = test("AUv3/parameterEventsLandAtTheirOffsets") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();

    unit.events.parameter(unit.address(unit.params.amount), 0.75f, unit.at(40));
    unit.events.parameter(unit.address(unit.params.amount), 0.25f, unit.at(10));
    unit.events.parameter(unit.address(unit.params.level), 0.2f, unit.at(5));
    check(unit.render() == noErr);

    check(plugin.numChanges == 3);
    check(isStep(unit.change(0), 2, 5, 0.2f));
    check(isStep(unit.change(1), 0, 10, 0.25f));
    check(isStep(unit.change(2), 0, 40, 0.75f));
    check(near(unit.change(1).previousValue, 0.f));
    check(near(unit.change(2).previousValue, 0.25f));

    // What the plugin reads from the parameter is the block's last value.
    check(near(plugin.amountSeen, 0.75f));
    check(near(unit.params.level.getValue(), 0.2f));

    check(unit.render() == noErr);
    check(plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 0.75f));
};

auto tImmediate = test("AUv3/anImmediateEventLandsAtItsOffset") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();
    auto address = unit.address(unit.params.amount);

    unit.events.parameter(address, 0.5f, AUEventSampleTimeImmediate);
    unit.events.parameter(address, 0.6f, AUEventSampleTimeImmediate + 20);
    unit.events.parameter(address, 0.7f, AUEventSampleTimeImmediate + 1000);
    check(unit.render() == noErr);

    check(plugin.numChanges == 3);
    check(isStep(unit.change(0), 0, 0, 0.5f));
    check(isStep(unit.change(1), 0, 20, 0.6f));
    check(isStep(unit.change(2), 0, maxBlock - 1, 0.7f));
    check(near(plugin.amountSeen, 0.7f));
};

auto tRampInBlock = test("AUv3/aRampInsideTheBlockIsALine") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();

    unit.events.ramp(unit.address(unit.params.amount), 1.f, unit.at(8), 32);
    check(unit.render() == noErr);

    check(plugin.numChanges == 1);
    check(unit.change(0).sampleOffset == 8);
    check(unit.change(0).rampSamples == 32);
    check(near(unit.change(0).previousValue, 0.f));
    check(near(unit.change(0).value, 1.f));
    check(near(unit.change(0).valueAt(24), 0.5f));
    check(near(plugin.amountSeen, 1.f));
};

// The host sends the ramp once; the wrapper carries it to its target.
auto tRampAcrossBlocks = test("AUv3/aRampAcrossBlocksIsOneLine") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();
    auto line = [](int sample) { return static_cast<float>(sample - 32) / 128.f; };

    unit.events.ramp(unit.address(unit.params.amount), 1.f, unit.at(32), 128);

    for (auto block = 0; block < 3; ++block)
    {
        check(unit.render() == noErr);
        check(plugin.numChanges == 1);

        const auto& change = unit.change(0);
        auto start = block * maxBlock;

        for (auto s = std::max(change.sampleOffset, 0); s < maxBlock; ++s)
            if (start + s >= 32)
                check(near(change.valueAt(s), std::min(1.f, line(start + s))));

        check(near(plugin.amountSeen, std::min(1.f, line(start + maxBlock))));
    }

    check(unit.render() == noErr);
    check(plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 1.f));
};

auto tRampSuperseded = test("AUv3/aLaterEventEndsARunningRamp") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();
    auto address = unit.address(unit.params.amount);

    unit.events.ramp(address, 1.f, unit.at(0), 128);
    check(unit.render() == noErr);
    check(near(plugin.amountSeen, 0.5f));

    unit.events.parameter(address, 0.2f, unit.at(16));
    check(unit.render() == noErr);
    check(plugin.numChanges == 2);
    check(unit.change(0).rampSamples == 64);
    check(isStep(unit.change(1), 0, 16, 0.2f));
    check(near(unit.change(1).previousValue, 0.625f));
    check(near(plugin.amountSeen, 0.2f));

    check(unit.render() == noErr);
    check(plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 0.2f));
};

auto tDiscreteSteps = test("AUv3/aRampOnADiscreteParameterSteps") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();

    unit.events.ramp(unit.address(unit.params.mode), 3.f, unit.at(10), 40);
    check(unit.render() == noErr);

    check(plugin.numChanges == 1);
    check(isStep(unit.change(0), 1, 10, unit.params.mode.toNormalized(3.f)));
    check(unit.params.mode.getIndex() == 3);
};

auto tHeldEvents = test("AUv3/aHeldParameterDropsTimedEvents") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();
    auto& listener = *plugin.hostEditListener();
    auto address = unit.address(unit.params.amount);

    listener.beginParameterEdit(0);
    unit.params.amount.setValue(0.4f);
    listener.performParameterEdit(0, 0.4f);

    unit.events.parameter(address, 0.9f, unit.at(10));
    unit.events.ramp(address, 0.1f, unit.at(20), 100);
    unit.events.parameter(unit.address(unit.params.level), 0.8f, unit.at(30));
    check(unit.render() == noErr);

    check(plugin.numChanges == 1);
    check(isStep(unit.change(0), 2, 30, 0.8f));
    check(near(unit.params.amount.getValue(), 0.4f));

    check(unit.render() == noErr);
    check(near(unit.params.amount.getValue(), 0.4f));
    listener.endParameterEdit(0);
};

// What a host schedules through the unit's own block reaches the render at its
// offset, a ramp as a ramp, and the tree has the host's value without the
// adapter writing it.
auto tScheduleBlock = test("AUv3/theScheduleBlockDeliversOffsetsAndRamps") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();
    auto* node = unit.host.parameterFor(unit.params.amount);
    auto schedule = unit.host.unit.scheduleParameterBlock;

    schedule(AUEventSampleTimeImmediate + 10, 0, node.address, 0.3f);
    check(unit.host.render(maxBlock) == noErr);
    check(plugin.numChanges == 1);
    check(isStep(unit.change(0), 0, 10, 0.3f));
    check(pumpUntil([&] { return near(node.value, 0.3f); }));

    schedule(AUEventSampleTimeImmediate, maxBlock, node.address, 0.9f);
    check(unit.host.render(maxBlock) == noErr);
    check(plugin.numChanges == 1);
    check(unit.change(0).rampSamples == maxBlock);
    check(near(unit.change(0).previousValue, 0.3f));
    check(near(plugin.amountSeen, 0.9f));
};

// The tree is written only for a plugin's own move, so the host's automation
// observers never hear their own automation back.
auto tNotEchoed = test("AUv3/hostAutomationReachesNoAutomationObserver") = []
{
    auto unit = AutomationUnit {};
    auto log = AutomationLog {unit.host.unit.parameterTree};
    auto amount = unit.address(unit.params.amount);
    auto level = unit.address(unit.params.level);

    unit.events.parameter(amount, 0.3f, unit.at(10));
    check(unit.render() == noErr);
    pumpFor(100);

    unit.events.ramp(amount, 0.9f, unit.at(0), 20 * maxBlock);

    for (auto block = 0; block < 20; ++block)
    {
        check(unit.render() == noErr);
        pumpFor(40);
    }

    check(near(unit.params.amount.getValue(), 0.9f));
    check(log.events.empty());

    unit.params.level.setValue(0.9f);
    check(pumpUntil([&] { return log.countFor(level) == 1; }));
    check(log.countFor(amount) == 0);
};

auto tLateRamp = test("AUv3/aRampThatBeganBeforeTheCycleIsTrimmed") = []
{
    auto unit = AutomationUnit {};

    unit.events.ramp(unit.address(unit.params.amount), 1.f, unit.at(-100), 200);
    check(unit.render() == noErr);

    check(unit.host.plugin().numChanges == 1);
    check(unit.change(0).sampleOffset == 0);
    check(unit.change(0).rampSamples == 100);
    check(near(unit.change(0).previousValue, 0.5f));
    check(near(unit.host.plugin().amountSeen, 0.5f + 0.5f * maxBlock / 100.f));
};

// A ramp the wrapper carries lands on its target when the stream breaks, and
// ends when the host writes the parameter itself.
auto tCarriedRampEnds = test("AUv3/aCarriedRampEndsWithTheStreamOrAWrite") = []
{
    auto unit = AutomationUnit {};
    auto& plugin = unit.host.plugin();
    auto* node = unit.host.parameterFor(unit.params.amount);

    auto startRamp = [&]
    {
        unit.params.amount.setValue(0.f);
        unit.events.ramp(node.address, 1.f, unit.at(0), 2 * maxBlock);
        check(unit.render() == noErr);
        check(near(plugin.amountSeen, 0.5f));
    };

    startRamp();
    check(unit.host.allocate());
    check(near(unit.params.amount.getValue(), 1.f));
    check(unit.render() == noErr);
    check(plugin.numChanges == 0);

    startRamp();
    [unit.host.unit reset];
    check(unit.render() == noErr);
    check(plugin.numChanges == 0);
    check(near(plugin.amountSeen, 1.f));

    startRamp();
    node.value = 0.3f;
    check(unit.render() == noErr);
    check(plugin.numChanges == 0);
    check(near(unit.params.amount.getValue(), 0.3f));
};
} // namespace
