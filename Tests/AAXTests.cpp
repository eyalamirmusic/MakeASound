// The AAX adapter hosted in-process: the description GetEffectDescriptions fills,
// the category mapping, a whole block through the process procedure, parameters
// and their text, the edit gate and gestures, bypass, the state chunk, MIDI in and
// out, the transport and latency.

#include "AAXTestHost.h"
#include "JuceFixtures.h"

#include <MakeASound/Plugin/AAX/Conversion.h>
#include <MakeASound/Plugin/AAX/State.h>

#include <AAX_CChunkDataParser.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/ThreadUtils.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <set>

// The test binary's bundle id, as ModuleId.cpp defines a module's. Outside the
// file's namespace, which does not enclose MakeASound::AAX.
std::string_view MakeASound::AAX::moduleBundleId() noexcept
{
    return AAXHost::bundleId;
}

namespace AAXTests
{
using namespace nano;
using namespace TestPlugins;
using namespace AAXHost;

// Wins over the Objective-C runtime's global Category, which an Apple header
// earlier in a unity batch can bring in.
using MakeASound::Category;

namespace
{
using Module::ScopedStandIn;

bool near(double a, double b, double tolerance = 1e-4)
{
    return std::abs(a - b) < tolerance;
}

template <typename Predicate>
bool pumpUntil(Predicate ready)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {5000});
}

void moveEveryParameter(GainParams& params)
{
    params.gain.setValue(-12.f);
    params.filter.cutoff.setValue(440.f);
    params.mode.setValue(2.f);
    params.bypass.setValue(1.f);
    params.width.setValue(0.9f);
}

// Mono in, stereo out, the output left as bindOutput prepared it.
struct WidePlugin : Plugin
{
    std::string_view name() const override { return "Wide"; }

    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }

    bool acceptsLayout(const BusLayout& proposed) const override
    {
        return proposed.getMainInputChannels() == 1
               && proposed.getMainOutputChannels() == 2;
    }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}
};

struct MixedParams : ParameterGroup
{
    MixedParams() { add(shown, hidden, steps); }

    FloatParam shown {"Shown", 0.f, 1.f, 0.5f};
    FloatParam hidden {"Hidden", 0.f, 1.f, 0.5f, {.automatable = false}};
    ChoiceParam steps {"Steps", {"A", "B", "C", "D"}, 0};
};

struct MixedPlugin : StatePlugin<State<MixedParams>>
{
    std::string_view name() const override { return "Mixed"; }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}
};

struct LatencyParams : ParameterGroup
{
    LatencyParams() { add(latency); }

    FloatParam latency {"Latency", 0.f, 1000.f, 0.f};
};

struct LatencyPlugin : StatePlugin<State<LatencyParams>>
{
    std::string_view name() const override { return "Latency"; }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}

    int latencySamples() const noexcept override
    {
        return static_cast<int>(std::lround(params.latency.getValue()));
    }

    void announceLatency() { notifyHostLatencyChanged(); }
};

FakeCollection describeTestModule()
{
    auto collection = FakeCollection {};
    check(Format::describeEffects(
              collection, describeModule(), bundleId, "Test Package")
          == AAX_SUCCESS);
    return collection;
}

std::set<int> stemIndicesOf(const FakeEffect& effect, FourCC code)
{
    auto indices = std::set<int> {};

    for (auto* component: effect.components)
        indices.insert(static_cast<int>(
            uint32_t(component->property(AAX_eProperty_PlugInID_Native))
            - code.toUint32()));

    return indices;
}

auto tDescribe = test("AAX/describesAnEffectPerPlugin") = []
{
    auto collection = describeTestModule();
    check(collection.effects.size() == 2);
    check(collection.manufacturer == "MakeASound Tests");
    check(collection.packageNames == std::vector<std::string> {"Test Package"});

    auto* gain = collection.effect("com.makeasound.tests.Gain");
    auto* echo = collection.effect("com.makeasound.tests.Echo");
    check(gain != nullptr && echo != nullptr);
    check(gain->names.front() == "Gain");
    check(echo->names.front() == "Echo");
    check(gain->categories == AAX_EPlugInCategory_Effect);
    check(echo->categories == AAX_ePlugInCategory_SWGenerators);
    check(gain->procs.count(kAAX_ProcPtrID_Create_EffectParameters) == 1);
};

// hasEditor() false: the effect registers no GUI proc, so Pro Tools shows its
// own controls; a plugin with an editor keeps the module's.
auto tNoEditorGUI = test("AAX/aPluginWithNoEditorRegistersNoGUI") = []
{
    auto gui = [](const FakeCollection& collection, const char* effect)
    {
        return collection.effect(effect)->procs.count(
            kAAX_ProcPtrID_Create_EffectGUI);
    };

    auto withEditor = gui(describeTestModule(), "com.makeasound.tests.Gain");

    auto standIn = ScopedStandIn<NoEditorGainPlugin>(Module::gainStandIn);
    auto collection = describeTestModule();

    check(gui(collection, "com.makeasound.tests.Gain") == 0);
    check(gui(collection, "com.makeasound.tests.Echo") == withEditor);
};

auto tStems = test("AAX/describesOnlyTheStemPairsThePluginAccepts") = []
{
    auto collection = describeTestModule();

    // The gain keeps its width; the instrument declares a stereo output.
    check(stemIndicesOf(*collection.effect("com.makeasound.tests.Gain"), "Gain")
          == std::set<int> {0, 2});
    check(stemIndicesOf(*collection.effect("com.makeasound.tests.Echo"), "Echo")
          == std::set<int> {4});

    for (auto* id: {"com.makeasound.tests.Gain", "com.makeasound.tests.Echo"})
    {
        for (auto* component: collection.effect(id)->components)
        {
            auto input = component->property(AAX_eProperty_InputStemFormat);
            check(input == component->property(AAX_eProperty_OutputStemFormat));
            check(input != AAX_eStemFormat_None);
        }
    }
};

auto tIds = test("AAX/theIdsAreTheModulesCodesAndUnique") = []
{
    auto collection = describeTestModule();
    auto natives = std::set<uint32_t> {};
    auto count = 0;

    for (const auto& [id, effect]: collection.effects)
    {
        for (auto* component: effect->components)
        {
            check(uint32_t(component->property(AAX_eProperty_ManufacturerID))
                  == FourCC("MaSo").toUint32());
            natives.insert(
                uint32_t(component->property(AAX_eProperty_PlugInID_Native)));
            ++count;
        }
    }

    check(uint32_t(collection.effect("com.makeasound.tests.Gain")
                       ->components.front()
                       ->property(AAX_eProperty_ProductID))
          == FourCC("Gain").toUint32());
    check(static_cast<int>(natives.size()) == count);
    check(Format::nativePluginId(describeModule().plugins[0], 2)
          == FourCC("Gain").toUint32() + 2);
};

auto tFields = test("AAX/theContextFieldsAreDescribed") = []
{
    auto collection = describeTestModule();
    auto field = [](const FakeComponent& component, AAX_CFieldIndex index)
    { return component.fields.at(index); };

    using Context = Format::AlgorithmContext;

    for (const auto& [id, effect]: collection.effects)
    {
        for (auto* component: effect->components)
        {
            check(component->processProc
                  == reinterpret_cast<void*>(&Format::processProc));
            check(field(*component, AAX_FIELD_INDEX(Context, inputs)).kind
                  == FieldKind::AudioIn);
            check(field(*component, AAX_FIELD_INDEX(Context, outputs)).kind
                  == FieldKind::AudioOut);
            check(field(*component, AAX_FIELD_INDEX(Context, numSamples)).kind
                  == FieldKind::BufferLength);

            auto data = field(*component, AAX_FIELD_INDEX(Context, privateData));
            check(data.kind == FieldKind::PrivateData);
            check(data.size == sizeof(Format::PrivateData));

            auto transport = field(*component, AAX_FIELD_INDEX(Context, transport));
            check(transport.kind == FieldKind::MidiNode);
            check(transport.nodeType == AAX_eMIDINodeType_Transport);
            check(component->property(AAX_eProperty_UsesTransport) == 1);

            auto state = field(*component, AAX_FIELD_INDEX(Context, parameterState));
            check(state.kind == FieldKind::DataIn);
            check(state.size == static_cast<int32_t>(sizeof(int64_t)));
            check(state.portType == AAX_eDataInPortType_Buffered);
        }
    }

    auto* gain = collection.effect("com.makeasound.tests.Gain")->components.front();
    check(field(*gain, AAX_FIELD_INDEX(Context, midiIn)).kind
          == FieldKind::PrivateData);
    check(field(*gain, AAX_FIELD_INDEX(Context, midiOut)).kind
          == FieldKind::PrivateData);

    auto* echo = collection.effect("com.makeasound.tests.Echo")->components.front();
    auto in = field(*echo, AAX_FIELD_INDEX(Context, midiIn));
    auto out = field(*echo, AAX_FIELD_INDEX(Context, midiOut));
    check(in.kind == FieldKind::MidiNode
          && in.nodeType == AAX_eMIDINodeType_LocalInput);
    check(out.kind == FieldKind::MidiNode
          && out.nodeType == AAX_eMIDINodeType_LocalOutput);
};

auto tCategory = test("AAX/theCategoryDefaultsByKindUnlessNamed") = []
{
    auto plugin = PluginDescription {};

    plugin.category = Category::Effect;
    check(Format::categoryFor(plugin) == AAX_EPlugInCategory_Effect);

    plugin.category = Category::Instrument;
    check(Format::categoryFor(plugin) == AAX_ePlugInCategory_SWGenerators);

    plugin.category = Category::MidiEffect;
    check(Format::categoryFor(plugin) == AAX_ePlugInCategory_SWGenerators);

    plugin.aaxCategory = AAXCategory::Reverb;
    check(Format::categoryFor(plugin) == AAX_ePlugInCategory_Reverb);

    plugin.category = Category::Effect;
    plugin.aaxCategory = AAXCategory::Dynamics;
    check(Format::categoryFor(plugin) == AAX_ePlugInCategory_Dynamics);

    // An instrument in Pro Tools' MIDI effect category, as a JUCE synth with
    // AAX_EPlugInCategory_MIDIEffect shipped.
    plugin.category = Category::Instrument;
    plugin.aaxCategory = AAXCategory::MidiEffect;
    check(Format::categoryFor(plugin) == AAX_EPlugInCategory_MIDIEffect);
};

auto tChunkCalls = test("AAX/chunkCallsAreOnTheMainThreadUnlessTurnedOff") = []
{
    auto chunkCalls = [](const FakeCollection& collection, const char* effect)
    {
        return collection.effect(effect)->property(
            AAX_eProperty_RequiresChunkCallsOnMainThread);
    };

    auto defaults = describeTestModule();
    check(chunkCalls(defaults, "com.makeasound.tests.Gain") == 1);
    check(chunkCalls(defaults, "com.makeasound.tests.Echo") == 1);

    auto module = describeModule();
    module.plugins[0].aaxChunkCallsOnMainThread = false;

    auto collection = FakeCollection {};
    check(Format::describeEffects(collection, module, bundleId, "Test Package")
          == AAX_SUCCESS);
    check(chunkCalls(collection, "com.makeasound.tests.Gain") == 0);
    check(chunkCalls(collection, "com.makeasound.tests.Echo") == 1);
};

auto tPrepare = test("AAX/initializePreparesThePluginAtTheControllersRate") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");

    check(host.plugin().spec.sampleRate == 48000);
    check(host.plugin().formatAtPrepare == PluginFormat::AAX);
};

auto tFractionalRate = test("AAX/aFractionalRateReachesThePluginUnrounded") = []
{
    auto host = AdapterHost<GainPlugin>(
        "Gain", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo, 44055.94);

    // AAX_CSampleRate is a float: the plugin gets that float, widened, not a
    // whole rate.
    auto reported = static_cast<double>(static_cast<AAX_CSampleRate>(44055.94));

    check(host.plugin().spec.sampleRate == reported);
    check(host.plugin().spec.sampleRate != 44056.0);
    check(host.plugin().spec.roundedSampleRate() == 44056);
};

auto tPrivateData = test("AAX/resetFieldDataPointsTheInstanceAtItsAdapter") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    check(host.privateData.adapter == host.adapter.get());
    check(host.wrapper().plugin().format() == PluginFormat::AAX);
};

auto tBlock = test("AAX/aBlockRunsTheGainOutOfPlaceAndInPlace") = []
{
    for (auto inPlace: {false, true})
    {
        auto host = AdapterHost<GainPlugin>("Gain");

        if (inPlace)
            host.processInPlace();

        host.fillInputs(0.5f);
        host.plugin().params.gain.setValue(-6.0206f);
        host.render(blockSize);

        check(host.plugin().processed == 1);
        check(near(host.plugin().seenInput[0][3], 0.5f));
        check(near(host.output(0, 0), 0.25f, 1e-3));
        check(near(host.output(1, blockSize - 1), 0.25f, 1e-3));
    }
};

auto tWider = test("AAX/aChannelPastTheInputsWidthIsZeroed") = []
{
    auto wide = ScopedStandIn<WidePlugin>(Module::gainStandIn);
    auto host = AdapterHost<WidePlugin>(
        "Gain", AAX_eStemFormat_Mono, AAX_eStemFormat_Stereo);

    host.fillInputs(0.5f);
    host.fillOutputs(9.f);
    host.render(blockSize);

    check(near(host.output(0, 10), 0.5f));
    check(near(host.output(1, 10), 0.f));
};

auto tMono = test("AAX/aMonoGainRunsMono") = []
{
    auto host =
        AdapterHost<GainPlugin>("Gain", AAX_eStemFormat_Mono, AAX_eStemFormat_Mono);
    check(host.wrapper().busLayout().getMainInputChannels() == 1);

    host.fillInputs(0.5f);
    host.render(blockSize);
    check(near(host.output(0, 5), 0.5f));
};

auto tInstrument = test("AAX/anInstrumentRendersWithNoInput") = []
{
    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_None, AAX_eStemFormat_Stereo);
    check(host.context.inputs == nullptr);

    host.render(blockSize);
    check(near(host.output(0, 0), 0.5f));
    check(near(host.output(1, blockSize - 1), 0.5f));
};

auto tInstrumentInputStem =
    test("AAX/anInstrumentIgnoresTheInputStemTheHostReports") = []
{
    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo);
    check(host.context.inputs != nullptr);
    check(host.wrapper().busLayout().getMainInputChannels() == 0);
    check(host.wrapper().busLayout().getMainOutputChannels() == 2);

    host.fillInputs(9.f);
    host.render(blockSize);
    check(near(host.output(0, 0), 0.5f));
    check(near(host.output(1, blockSize - 1), 0.5f));
};

auto tLongBlock = test("AAX/aBlockPastTheMaximumIsRenderedInSlices") = []
{
    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo);

    host.fillOutputs(9.f);
    host.midiIn.add(1500, {0x90, 60, 100});
    host.render(2500);

    check(near(host.output(0, 0), 0.5f));
    check(near(host.output(1, 2499), 0.5f));

    // The last slice saw nothing; the echo left at its place in the host block.
    check(host.plugin().numEvents == 0);
    check(host.midiOut.numPosted == 1);
    check(host.midiOut.postedIs(0, 1500, {0x90, 60, 100}));
};

auto tParamIds = test("AAX/theParameterIdsAreTheHostIdsInHex") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    const auto& list = host.plugin().parameters();

    auto count = int32_t {};
    host.adapter->GetNumberOfParameters(&count);
    check(count == list.size());

    // Byte for byte what the adapter registered before the identity core: the
    // host id in eight lowercase hex digits.
    for (auto i = 0; i < count; ++i)
    {
        auto id = AAX_CString {};
        check(host.adapter->GetParameterIDFromIndex(i, &id) == AAX_SUCCESS);

        check(id.StdString()
              == eacp::Strings::format("{:08x}", list.entry(i).hostId));
        check(id.StdString() == list.entry(i).aaxId);
        check(host.adapter->indexOf(id.Get()) == i);
    }

    check(host.adapter->indexOf("0123abcd") == -1);
    check(host.adapter->indexOf(nullptr) == -1);
};

auto tParamInfo = test("AAX/onlyExposedParametersWithTheirSteps") = []
{
    auto mixed = ScopedStandIn<MixedPlugin>(Module::gainStandIn);
    auto host = AdapterHost<MixedPlugin>("Gain");
    const auto& params = host.plugin().params;

    // Shown and steps, and the bypass the wrapper adds to an effect with none.
    auto count = int32_t {};
    host.adapter->GetNumberOfParameters(&count);
    check(count == 3);

    auto steps = int32_t {};
    auto type = AAX_EParameterType {};
    host.adapter->GetParameterNumberOfSteps(host.idOf(params.steps).data(), &steps);
    host.adapter->GetParameterType(host.idOf(params.steps).data(), &type);
    check(steps == 4 && type == AAX_eParameterType_Discrete);

    host.adapter->GetParameterType(host.idOf(params.shown).data(), &type);
    check(type == AAX_eParameterType_Continuous);

    auto automatable = AAX_CBoolean {};
    host.adapter->GetParameterIsAutomatable(host.idOf(params.shown).data(),
                                            &automatable);
    check(automatable);
    check(host.adapter->GetParameterIsAutomatable(host.idOf(params.hidden).data(),
                                                  &automatable)
          == AAX_ERROR_INVALID_PARAMETER_ID);

    auto name = AAX_CString {};
    host.adapter->GetParameterName(host.idOf(params.shown).data(), &name);
    check(name.StdString() == "Shown");
};

auto tParamText =
    test("AAX/theDisplayDelegateFormatsAndParsesThroughTheParameter") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    const auto& params = host.plugin().params;
    auto gainId = host.idOf(params.gain);

    auto text = AAX_CString {};
    check(host.adapter->GetParameterStringFromValue(gainId.data(), 0.5, &text, 64)
          == AAX_SUCCESS);
    check(text.StdString() == params.gain.valueToText(params.gain.toPlain(0.5f)));

    auto value = 0.0;
    check(host.adapter->GetParameterValueFromString(
              host.idOf(params.mode).data(), &value, AAX_CString("Warm"))
          == AAX_SUCCESS);
    check(near(value, 0.5));

    auto minus6 = AAX_CString(params.gain.valueToText(-6.f).c_str());
    check(host.adapter->GetParameterValueFromString(gainId.data(), &value, minus6)
          == AAX_SUCCESS);
    check(near(params.gain.toPlain(static_cast<float>(value)), -6.f, 1e-2));

    // Text that yields no finite number keeps the value.
    host.plugin().params.gain.setValue(-20.f);

    for (auto* typed: {"nan", "inf"})
    {
        check(host.adapter->GetParameterValueFromString(
                  gainId.data(), &value, AAX_CString(typed))
              == AAX_SUCCESS);
        check(near(value, params.gain.getNormalized()));
    }
};

auto tHostWrite = test("AAX/aHostWriteLandsInTheNextBlock") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;

    check(host.hostWrites(gain, gain.toNormalized(-6.0206f)) == AAX_SUCCESS);
    check(near(gain.getValue(), -6.0206f, 1e-3));
    check(near(host.hostValue(gain), gain.toNormalized(-6.0206f)));
    check(host.controller.numPackets == 0);

    host.fillInputs(1.f);
    host.render(blockSize);
    check(near(host.output(0, 7), 0.5f, 1e-3));
};

auto tGesture = test("AAX/aGestureTouchesSetsAndReleasesAndHoldsTheParameter") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    auto& listener = *host.plugin().hostEditListener();
    auto index = host.plugin().parameters().indexOf(&gain);
    auto id = host.idOf(gain);
    auto& edits = host.controller.edits;

    listener.beginParameterEdit(index);
    check(!edits.empty() && edits.back().is(EditKind::Touch, id));

    // The host's own write is dropped while the plugin holds the parameter.
    host.controller.echo = false;
    host.hostWrites(gain, gain.toNormalized(-30.f));
    check(near(gain.getValue(), 0.f));
    host.controller.echo = true;

    gain.setValue(-12.f);
    edits.clear();
    listener.performParameterEdit(index, gain.getNormalized());

    auto set = std::find_if(edits.begin(),
                            edits.end(),
                            [](const Edit& edit)
                            { return edit.kind == EditKind::SetValue; });
    check(set != edits.end() && set->is(EditKind::SetValue, id));
    check(near(set->value, gain.toNormalized(-12.f)));
    check(near(host.hostValue(gain), gain.toNormalized(-12.f)));
    check(near(gain.getValue(), -12.f));

    listener.endParameterEdit(index);
    check(edits.back().is(EditKind::Release, id));

    host.hostWrites(gain, gain.toNormalized(-30.f));
    check(near(gain.getValue(), -30.f, 1e-3));
};

auto tBypass = test("AAX/theMasterBypassIsTheBypassParameter") = []
{
    {
        auto host = AdapterHost<GainPlugin>("Gain");
        auto id = AAX_CString {};
        check(host.adapter->GetMasterBypassParameter(&id) == AAX_SUCCESS);
        check(id.StdString()
              == std::string(host.idOf(host.plugin().params.bypass).data()));

        host.hostWrites(host.plugin().params.bypass, 1.0);
        check(host.plugin().params.bypass.isOn());
    }

    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo);
    auto id = AAX_CString("x");
    check(host.adapter->GetMasterBypassParameter(&id) == AAX_SUCCESS);
    check(id.StdString().empty());
};

struct Chunk
{
    std::vector<char> storage;

    AAX_SPlugInChunk& get()
    {
        return *reinterpret_cast<AAX_SPlugInChunk*>(storage.data());
    }
};

template <typename P>
Chunk saveChunk(AdapterHost<P>& host)
{
    auto id = AAX_CTypeID {};
    check(host.adapter->GetChunkIDFromIndex(0, &id) == AAX_SUCCESS);
    check(id == Format::chunkId);

    auto size = uint32_t {};
    check(host.adapter->GetChunkSize(id, &size) == AAX_SUCCESS);
    check(size > 0);

    auto chunk = Chunk {};
    chunk.storage.resize(sizeof(AAX_SPlugInChunk) + size);
    check(host.adapter->GetChunk(id, &chunk.get()) == AAX_SUCCESS);
    check(chunk.get().fSize == static_cast<int32_t>(size));
    check(chunk.get().fChunkID == Format::chunkId);
    return chunk;
}

auto tState = test("AAX/theChunkRoundTripsTheState") = []
{
    auto count = int32_t {};

    auto source = AdapterHost<GainPlugin>("Gain");
    source.adapter->GetNumberOfChunks(&count);
    check(count == 1);

    moveEveryParameter(source.plugin().params);
    source.plugin().state.preset = "Saved";
    source.plugin().state.markChanged();
    pumpUntil([&] { return source.plugin().isStateSnapshotCurrent(); });

    auto chunk = saveChunk(source);

    auto target = AdapterHost<GainPlugin>("Gain");
    check(target.adapter->SetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(near(params.filter.cutoff.getValue(), 440.f, 1e-2));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());
    check(near(params.width.getValue(), 0.9f));
    check(pumpUntil([&] { return target.plugin().state.preset == "Saved"; }));

    // The host's view of each value follows the load.
    check(near(target.hostValue(params.gain), params.gain.getNormalized()));
    check(near(target.hostValue(params.mode), 1.0));

    check(target.adapter->SetChunk('abcd', &chunk.get())
          == AAX_ERROR_INVALID_CHUNK_ID);
};

auto tStateZeroSize = test("AAX/aChunkWhoseSizeTheHostLeftZeroIsFilledAndSized") = []
{
    auto source = AdapterHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);

    auto size = uint32_t {};
    check(source.adapter->GetChunkSize(Format::chunkId, &size) == AAX_SUCCESS);
    check(size > 0);

    auto chunk = Chunk {};
    chunk.storage.resize(sizeof(AAX_SPlugInChunk) + size);
    chunk.get().fSize = 0;
    check(source.adapter->GetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);
    check(chunk.get().fSize == static_cast<int32_t>(size));
    check(chunk.get().fChunkID == Format::chunkId);
    check(chunk.get().fVersion == 1);

    auto target = AdapterHost<GainPlugin>("Gain");
    check(target.adapter->SetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());
};

auto tStateInserted = test("AAX/aParameterInsertedMidListKeepsTheOthers") = []
{
    auto source = AdapterHost<GainPlugin>("Gain");
    moveEveryParameter(source.plugin().params);
    auto chunk = saveChunk(source);

    auto newer = ScopedStandIn<NewerGainPlugin>(Module::gainStandIn);
    auto target = AdapterHost<NewerGainPlugin>("Gain");
    check(target.adapter->SetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);

    const auto& params = target.plugin().params;
    check(near(params.gain.getValue(), -12.f));
    check(near(params.drive.getValue(), 0.25f));
    check(params.mode.getIndex() == 2);
    check(params.bypass.isOn());
    check(near(target.hostValue(params.drive), params.drive.getNormalized()));
};

auto tSaveOffThread = test("AAX/aSaveFromAWorkerReturnsWhileTheMainThreadSpins") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    host.plugin().params.gain.setValue(-6.f);

    auto chunk = Chunk {};
    auto result = AAX_Result {AAX_ERROR_UNIMPLEMENTED};
    auto done = std::atomic<bool> {false};

    auto saver = eacp::Threads::Thread(
        [&]
        {
            auto size = uint32_t {};
            result = host.adapter->GetChunkSize(Format::chunkId, &size);

            if (result == AAX_SUCCESS)
            {
                chunk.storage.resize(sizeof(AAX_SPlugInChunk) + size);
                chunk.get().fSize = static_cast<int32_t>(size);
                result = host.adapter->GetChunk(Format::chunkId, &chunk.get());
            }

            done = true;
        });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (!done && std::chrono::steady_clock::now() < deadline)
        eacp::Threads::yieldCurrentThread();

    check(done.load());
    saver.join();
    check(result == AAX_SUCCESS);

    auto target = AdapterHost<GainPlugin>("Gain");
    check(target.adapter->SetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);
    check(near(target.plugin().params.gain.getValue(), -6.f));
};

auto tCompare = test("AAX/compareActiveChunkComparesTheParameters") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto chunk = saveChunk(host);
    auto equal = AAX_CBoolean {false};

    check(host.adapter->CompareActiveChunk(&chunk.get(), &equal) == AAX_SUCCESS);
    check(equal);

    // The master bypass is left out of the compare, as the SDK leaves it.
    host.plugin().params.bypass.setValue(1.f);
    host.adapter->CompareActiveChunk(&chunk.get(), &equal);
    check(equal);

    host.plugin().params.gain.setValue(-3.f);
    host.adapter->CompareActiveChunk(&chunk.get(), &equal);
    check(!equal);

    chunk.get().fChunkID = 'elck';
    host.adapter->CompareActiveChunk(&chunk.get(), &equal);
    check(equal);

    chunk.get().fChunkID = 'juce';
    host.adapter->CompareActiveChunk(&chunk.get(), &equal);
    check(equal);
};

// A JUCE build's session, as its AAX wrapper leaves one.

using JuceFixtures::FixturePlugin;

Chunk chunkOf(AAX_CTypeID id, std::string_view bytes)
{
    auto chunk = Chunk {};
    chunk.storage.resize(sizeof(AAX_SPlugInChunk) + bytes.size());
    Format::writeChunk(chunk.get(), bytes);
    chunk.get().fChunkID = id;
    return chunk;
}

auto tJuceChunk = test("AAX/aJuceChunkLoadsThroughThePluginsReader") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto target = AdapterHost<FixturePlugin>("Gain");
    auto chunk = chunkOf(Format::juceChunkId, JuceFixtures::blob());

    check(target.adapter->SetChunk(Format::juceChunkId, &chunk.get())
          == AAX_SUCCESS);

    auto& plugin = target.plugin();
    check(plugin.legacyLoads == 1);
    check(plugin.origin == ForeignOrigin::JuceAAX);
    check(plugin.context == StateContext::Session);
    check(JuceFixtures::holdsFixtureValues(plugin.params));
    check(near(target.hostValue(plugin.params.cutoff),
               plugin.params.cutoff.getNormalized()));

    // Neither JUCE chunk lights the compare light.
    auto equal = AAX_CBoolean {false};
    check(target.adapter->CompareActiveChunk(&chunk.get(), &equal) == AAX_SUCCESS);
    check(equal);

    // Only our own chunk is listed, so the next save is the native document.
    auto count = int32_t {};
    target.adapter->GetNumberOfChunks(&count);
    check(count == 1);

    auto saved = saveChunk(target);
    auto again = AdapterHost<FixturePlugin>("Gain");
    check(again.adapter->SetChunk(Format::chunkId, &saved.get()) == AAX_SUCCESS);
    check(again.plugin().legacyLoads == 0);
    check(JuceFixtures::holdsFixtureValues(again.plugin().params));
};

auto tJuceRefused = test("AAX/aJuceChunkThePluginRefusesMovesNothing") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto target = AdapterHost<FixturePlugin>("Gain");
    target.plugin().refuse = true;

    auto chunk = chunkOf(Format::juceChunkId, JuceFixtures::blob());
    check(target.adapter->SetChunk(Format::juceChunkId, &chunk.get())
          == AAX_SUCCESS);
    check(target.plugin().legacyLoads == 1);
    check(JuceFixtures::holdsDefaults(target.plugin().params));
    check(near(target.hostValue(target.plugin().params.cutoff),
               target.plugin().params.cutoff.getNormalized()));
};

auto tJuceControls = test("AAX/aControlsChunkSetsTheParametersWhoseIdsItNames") = []
{
    auto source = AdapterHost<GainPlugin>("Gain");
    check(source.hostWrites(source.plugin().params.gain, 0.25) == AAX_SUCCESS);
    check(source.hostWrites(source.plugin().params.mode, 1.0) == AAX_SUCCESS);

    // The SDK's own controls chunk, which a JUCE build lists beside 'juce'.
    auto size = uint32_t {};
    check(source.adapter->AAX_CEffectParameters::GetChunkSize(
              Format::controlsChunkId, &size)
          == AAX_SUCCESS);

    auto chunk = Chunk {};
    chunk.storage.resize(sizeof(AAX_SPlugInChunk) + size);
    chunk.get().fSize = static_cast<int32_t>(size);
    check(source.adapter->AAX_CEffectParameters::GetChunk(Format::controlsChunkId,
                                                          &chunk.get())
          == AAX_SUCCESS);

    auto target = AdapterHost<GainPlugin>("Gain");
    check(target.adapter->SetChunk(Format::controlsChunkId, &chunk.get())
          == AAX_SUCCESS);

    const auto& params = target.plugin().params;
    check(near(params.gain.getNormalized(), 0.25));
    check(params.mode.getIndex() == 2);
    check(near(target.hostValue(params.gain), 0.25));

    auto equal = AAX_CBoolean {false};
    target.plugin().params.gain.setValue(-3.f);
    check(target.adapter->CompareActiveChunk(&chunk.get(), &equal) == AAX_SUCCESS);
    check(equal);
};

auto tJuceOffThread = test("AAX/aJuceChunkFromAWorkerLoadsOnTheMessageThread") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto target = AdapterHost<FixturePlugin>("Gain");
    auto chunk = chunkOf(Format::juceChunkId, JuceFixtures::blob());

    auto result = AAX_Result {AAX_ERROR_UNIMPLEMENTED};
    auto loader = eacp::Threads::Thread(
        [&]
        { result = target.adapter->SetChunk(Format::juceChunkId, &chunk.get()); });
    loader.join();

    check(result == AAX_SUCCESS);
    check(target.plugin().legacyLoads == 0);
    check(pumpUntil([&] { return target.plugin().legacyLoads == 1; }));
    check(JuceFixtures::holdsFixtureValues(target.plugin().params));
    check(near(target.hostValue(target.plugin().params.cutoff),
               target.plugin().params.cutoff.getNormalized()));
};

auto tMidiIn = test("AAX/notesArriveAtTheirTimestamps") = []
{
    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo);

    host.midiIn.add(40, {0x80, 60, 0});
    host.midiIn.add(10, {0x91, 60, 127});
    host.midiIn.add(20, {0xb1, 123, 0});
    host.render(blockSize);

    const auto& plugin = host.plugin();
    check(plugin.numEvents == 3);
    check(plugin.events[0].isNoteOn() && plugin.events[0].sampleOffset == 10);
    check(plugin.events[0].channel == 1);
    check(plugin.events[1].isControlChange() && plugin.events[1].sampleOffset == 20);
    check(plugin.events[2].isNoteOff() && plugin.events[2].sampleOffset == 40);

    // Past the block it lands on the last sample.
    host.midiIn.clear();
    host.midiIn.add(500, {0x90, 61, 1});
    host.render(blockSize);
    check(plugin.numEvents == 1 && plugin.events[0].sampleOffset == blockSize - 1);
};

auto tSysEx = test("AAX/aSysExSplitAcrossPacketsIsAssembled") = []
{
    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo);

    host.midiIn.add(5, {0xf0, 0x7e, 0x7f, 0x09});
    host.midiIn.add(5, {0x01, 0xf7});
    host.render(blockSize);

    const auto& plugin = host.plugin();
    check(plugin.numEvents == 1);

    const auto* sysEx = plugin.events[0].asSysEx();
    check(sysEx != nullptr && sysEx->size == 6);
    check(sysEx->data[0] == 0xf0 && sysEx->data[4] == 0x01
          && sysEx->data[5] == 0xf7);

    // The plugin echoed it, but only channel-voice messages leave.
    check(host.midiOut.numPosted == 0);
};

auto tMidiOut = test("AAX/theEchoLeavesThroughTheOutputNode") = []
{
    auto host = AdapterHost<SynthPlugin>(
        "Echo", AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo);

    host.midiIn.add(3, {0x90, 64, 90});
    host.midiIn.add(30, {0xe0, 0, 0x50});
    host.midiIn.add(33, {0x80, 64, 0});
    host.render(blockSize);

    check(host.midiOut.numPosted == 3);
    check(host.midiOut.postedIs(0, 3, {0x90, 64, 90}));
    check(host.midiOut.postedIs(1, 30, {0xe0, 0, 0x50}));
    check(host.midiOut.postedIs(2, 33, {0x80, 64, 0}));
};

auto tNoMidiNodes = test("AAX/aLayoutWithNoMidiLeavesTheNodesAlone") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    host.midiIn.add(3, {0x90, 64, 90});
    host.render(blockSize);
    check(host.midiOut.numPosted == 0);
};

auto tPlayhead = test("AAX/thePlayheadComesFromTheTransport") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& transport = host.transport;
    transport.tempo = 90.0;
    transport.meterNumerator = 3;
    transport.meterDenominator = 8;
    transport.playing = true;
    transport.sample = 48000;
    transport.ticks = static_cast<int64_t>(8 * Format::ticksPerQuarter);
    transport.looping = true;
    transport.loopStart = static_cast<int64_t>(4 * Format::ticksPerQuarter);
    transport.loopEnd = static_cast<int64_t>(12 * Format::ticksPerQuarter);
    host.render(blockSize);

    auto playhead = host.plugin().playhead;
    check(playhead.isValid && playhead.isPlaying && playhead.isLooping);
    check(near(playhead.bpm, 90.0));
    check(playhead.timeSignature.numerator == 3);
    check(playhead.timeSignature.denominator == 8);
    check(playhead.sampleTime == 48000);
    check(near(playhead.ppqPosition, 8.0));
    check(near(playhead.loopStartPpq, 4.0) && near(playhead.loopEndPpq, 12.0));

    transport.answers = false;
    host.render(blockSize);
    check(!host.plugin().playhead.isValid);

    // A later slice of a long block is further on.
    auto later = Format::advance(playhead, 24000, 48000.0);
    check(later.sampleTime == 72000);
    check(near(later.ppqPosition, 8.75));
};

auto tLatency = test("AAX/aLatencyChangeReachesSetSignalLatency") = []
{
    auto standIn = ScopedStandIn<LatencyPlugin>(Module::gainStandIn);
    auto host = AdapterHost<LatencyPlugin>("Gain");
    auto& latency = host.plugin().params.latency;

    check(host.controller.latency == 0);
    auto calls = host.controller.latencyCalls;

    host.hostWrites(latency, latency.toNormalized(256.f));
    check(host.controller.latency == 256);
    check(host.controller.latencyCalls == calls + 1);

    host.hostWrites(latency, latency.toNormalized(256.f));
    check(host.controller.latencyCalls == calls + 1);

    latency.setValue(64.f);
    host.plugin().announceLatency();
    check(host.controller.latency == 64);

    latency.setValue(32.f);
    check(host.adapter->TimerWakeup() == AAX_SUCCESS);
    check(host.controller.latency == 32);
};

auto tTrackName = test("AAX/aTrackNameNotificationReachesTheTrackInfo") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    check(!plugin.trackInfo().isValid);

    auto name = AAX_CString("Lead Vocal");
    check(host.adapter->NotificationReceived(
              AAX_eNotificationEvent_TrackNameChanged, &name, sizeof(name))
          == AAX_SUCCESS);
    check(plugin.trackInfoChanges == 1);
    check(plugin.trackInfo().isValid);
    check(plugin.trackInfo().name == "Lead Vocal");

    // Any other notification, or one with no data, says nothing about the track.
    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_SessionPathChanged, &name, sizeof(name));
    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_TrackNameChanged, nullptr, 0);
    check(plugin.trackInfoChanges == 1);
};

auto tOffline = test("AAX/theOfflineModeNotificationsReachTheBlock") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    check(currentPluginFormat() == PluginFormat::AAX);

    host.render(blockSize);
    check(!host.plugin().offline);

    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_EnteringOfflineMode, nullptr, 0);
    host.render(blockSize);
    check(host.plugin().offline);

    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_ExitingOfflineMode, nullptr, 0);
    host.render(blockSize);
    check(!host.plugin().offline);
};

// As the other formats: entering or leaving offline mode prepares again at
// once, as EffectInit did, and the next block agrees; a notification that
// changes nothing prepares nothing.
auto tOfflineAgain = test("AAX/theOfflineModeNotificationsPrepareAgain") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& plugin = host.plugin();
    auto prepares = plugin.prepares;
    auto spec = plugin.spec;
    check(!spec.isOffline);

    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_EnteringOfflineMode, nullptr, 0);
    check(plugin.prepares == prepares + 1);
    check(plugin.spec.isOffline);
    check(plugin.spec.sampleRate == spec.sampleRate);
    check(plugin.spec.maxBlockSize == spec.maxBlockSize);
    host.render(blockSize);
    check(plugin.offline);

    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_EnteringOfflineMode, nullptr, 0);
    check(plugin.prepares == prepares + 1);

    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_ExitingOfflineMode, nullptr, 0);
    check(plugin.prepares == prepares + 2);
    check(!plugin.spec.isOffline);
    host.render(blockSize);
    check(!plugin.offline);

    host.adapter->NotificationReceived(
        AAX_eNotificationEvent_ExitingOfflineMode, nullptr, 0);
    check(plugin.prepares == prepares + 2);
};

// FakeController::GetHostName answers "MakeASound Tests".
auto tHostName = test("AAX/effectInitTellsThePluginTheHostName") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    check(host.plugin().hostName() == "MakeASound Tests");
};

auto tMirror = test("AAX/aValueThePluginMovesReachesTheHostOnTheTimer") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;

    gain.setValue(-24.f);
    check(!near(host.hostValue(gain), gain.getNormalized()));

    host.adapter->TimerWakeup();
    check(near(host.hostValue(gain), gain.getNormalized()));

    // A host value the plugin snapped is left as the host wrote it.
    auto& mode = host.plugin().params.mode;
    host.hostWrites(mode, 0.4);
    host.adapter->TimerWakeup();
    check(near(host.hostValue(mode), 0.4));
};

auto tBulkValues = test("AAX/manyValuesChangedMirrorsEveryValueAtOnce") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& params = host.plugin().params;

    // Even one the host wrote and the plugin snapped: the plugin says all moved.
    host.hostWrites(params.mode, 0.4);
    moveEveryParameter(params);
    params.mode.setValue(1.f);
    host.plugin().notifyHostParameterValuesChanged();

    check(near(host.hostValue(params.gain), params.gain.getNormalized()));
    check(near(host.hostValue(params.filter.cutoff),
               params.filter.cutoff.getNormalized()));
    check(near(host.hostValue(params.mode), 0.5));
};

int32_t numberOfChanges(AdapterHost<GainPlugin>& host)
{
    auto count = int32_t {-1};
    check(host.adapter->GetNumberOfChanges(&count) == AAX_SUCCESS);
    return count;
}

auto tStateChanges = test("AAX/markChangedCountsAsAChangeToTheSession") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto before = numberOfChanges(host);

    host.plugin().state.preset = "Edited";
    host.plugin().state.markChanged();
    check(numberOfChanges(host) == before + 1);

    host.plugin().state.markChanged();
    check(numberOfChanges(host) == before + 2);

    // A chunk the host loads is not a change of the plugin's, and with the
    // parameters as they are it moves no parameter either.
    auto source = AdapterHost<GainPlugin>("Gain");
    source.plugin().state.preset = "Other";
    source.plugin().state.markChanged();
    pumpUntil([&] { return source.plugin().isStateSnapshotCurrent(); });
    auto chunk = saveChunk(source);

    check(host.adapter->SetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);
    check(pumpUntil([&] { return host.plugin().state.preset == "Other"; }));
    check(numberOfChanges(host) == before + 2);
};

// An effect with no bypass parameter: the description says it can bypass, the
// wrapper's bypass is the master bypass, and the host's write reaches the audio.
auto tAddedBypass = test("AAX/theWrappersBypassIsTheMasterBypass") = []
{
    auto standIn = ScopedStandIn<UnbypassedGainPlugin>(Module::gainStandIn);
    auto collection = describeTestModule();

    for (auto* component: collection.effect("com.makeasound.tests.Gain")->components)
        check(component->property(AAX_eProperty_CanBypass) != 0);

    auto host = AdapterHost<UnbypassedGainPlugin>("Gain");
    const auto& list = host.plugin().parameters();
    auto& bypass = list[list.bypassIndex()];
    check(list.entry(list.bypassIndex()).id == "__bypass");

    auto id = AAX_CString {};
    check(host.adapter->GetMasterBypassParameter(&id) == AAX_SUCCESS);
    check(id.StdString() == std::string(host.idOf(bypass).data()));

    host.plugin().params.gain.setValue(6.f);
    host.fillInputs(0.5f);
    check(host.hostWrites(bypass, 1.0) == AAX_SUCCESS);
    check(bypass.getValue() == 1.f);

    // Past the 480-sample crossfade.
    for (auto b = 0; b < 10; ++b)
        host.render(blockSize);

    check(host.output(0, 0) == 0.5f);
    check(host.output(1, blockSize - 1) == 0.5f);
};

// A JUCE port under the identity core: the ids JUCE 8.0.12's AAX wrapper gave
// its parameters and its effects, and the sessions its build left.

std::vector<std::string> registeredIds(Format::Adapter& adapter)
{
    auto count = int32_t {};
    adapter.GetNumberOfParameters(&count);

    auto ids = std::vector<std::string> {};

    for (auto i = 0; i < count; ++i)
    {
        auto id = AAX_CString {};
        check(adapter.GetParameterIDFromIndex(i, &id) == AAX_SUCCESS);
        ids.push_back(id.StdString());
    }

    return ids;
}

std::string masterBypassOf(Format::Adapter& adapter)
{
    auto id = AAX_CString {};
    check(adapter.GetMasterBypassParameter(&id) == AAX_SUCCESS);
    return id.StdString();
}

AAX_Result hostWritesId(Format::Adapter& adapter, AAX_CParamID id, double value)
{
    auto result = adapter.UpdateParameterNormalizedValue(
        id, value, AAX_eUpdateSource_Unspecified);
    adapter.GenerateCoefficients();
    return result;
}

bool isAutomatable(Format::Adapter& adapter, AAX_CParamID id)
{
    auto automatable = AAX_CBoolean {false};
    check(adapter.GetParameterIsAutomatable(id, &automatable) == AAX_SUCCESS);
    return automatable;
}

auto tJuceIds = test("AAX/aJuceSchemesParameterIdsAreJuces") = []
{
    auto host = AdapterHost<FixturePlugin>(JuceEffect {});
    auto& params = host.plugin().params;

    // Each leaf's own id, the group's left out, and the added bypass last as
    // JUCE's own: "MasterBypassID".
    check(registeredIds(*host.adapter)
          == std::vector<std::string> {"cutoff",
                                       "mode",
                                       "enabled",
                                       "voices",
                                       "attack",
                                       "tone&\xc3\xa9\"<>",
                                       "extra",
                                       "MasterBypassID"});
    check(masterBypassOf(*host.adapter) == "MasterBypassID");

    check(hostWritesId(*host.adapter, "cutoff", 0.25) == AAX_SUCCESS);
    check(near(params.cutoff.getNormalized(), 0.25));
    check(hostWritesId(*host.adapter, "tone&\xc3\xa9\"<>", 0.75) == AAX_SUCCESS);
    check(near(params.tone.get(), 0.75f));
    check(hostWritesId(*host.adapter, "MasterBypassID", 1.0) == AAX_SUCCESS);
    check(JuceFixtures::addedBypassOf(host.plugin()) == 1.f);

    // MakeASound's ids name nothing here.
    check(host.adapter->indexOf("54d1526f") == -1);
    check(host.adapter->indexOf("env/attack") == -1);
};

// JUCE's AAX (addAudioProcessorParameters): Discrete only for a choice or a bool,
// and every parameter min(getNumSteps(), 2048) steps, so an int is Continuous
// with one step per value and a float Continuous with 2048, under either JUCE
// scheme. MakeASound's own scheme makes any stepped parameter Discrete
// (onlyExposedParametersWithTheirSteps).
auto tJuceSteps = test("AAX/aJuceSchemesStepsAndTypesAreJuces") = []
{
    struct Expected
    {
        std::string_view id;
        std::string_view legacyId;
        int32_t steps;
        AAX_EParameterType type;
    };

    constexpr auto discrete = AAX_eParameterType_Discrete;
    constexpr auto continuous = AAX_eParameterType_Continuous;
    constexpr Expected expected[] = {
        {"cutoff", "0", 2048, continuous},
        {"mode", "1", 3, discrete},
        {"enabled", "2", 2, discrete},
        {"voices", "3", 16, continuous},
        {"attack", "4", 2048, continuous},
        {"MasterBypassID", "MasterBypassID", 2, discrete}};

    for (auto legacy: {false, true})
    {
        auto host = AdapterHost<FixturePlugin>(
            JuceEffect {legacy ? "com.juce.tests.legacy" : juceBundleId});

        for (const auto& param: expected)
        {
            auto id = std::string(legacy ? param.legacyId : param.id);
            auto steps = int32_t {};
            auto type = AAX_EParameterType {};
            check(host.adapter->GetParameterNumberOfSteps(id.c_str(), &steps)
                  == AAX_SUCCESS);
            check(host.adapter->GetParameterType(id.c_str(), &type) == AAX_SUCCESS);
            check(steps == param.steps);
            check(type == param.type);
        }
    }
};

auto tJuceDeclaredBypass =
    test("AAX/aDeclaredBypassIsMasterBypassIDUnderAJuceScheme") = []
{
    auto host = AdapterHost<GainPlugin>(JuceEffect {"com.juce.tests.gain"});
    auto& params = host.plugin().params;

    check(registeredIds(*host.adapter)
          == std::vector<std::string> {
              "Gain", "Cutoff", "Mode", "MasterBypassID", "Width"});
    check(masterBypassOf(*host.adapter) == "MasterBypassID");

    check(host.hostWrites(params.bypass, 1.0) == AAX_SUCCESS);
    check(params.bypass.isOn());
};

// JUCE's AAX wrapper gives an instrument MasterBypassID too; MakeASound's scheme
// gives one none.
auto tJuceInstrumentBypass =
    test("AAX/aJuceInstrumentsAddedBypassIsMasterBypassID") = []
{
    auto collection = FakeCollection {};
    check(Format::describeEffects(
              collection, juceModule(), juceBundleId, "JUCE Package")
          == AAX_SUCCESS);

    for (auto* component: collection.effect("com.juce.tests.echo")->components)
        check(component->property(AAX_eProperty_CanBypass) != 0);

    auto native = describeTestModule();

    for (auto* component: native.effect("com.makeasound.tests.Echo")->components)
        check(component->property(AAX_eProperty_CanBypass) == 0);

    auto host = AdapterHost<SynthPlugin>(JuceEffect {"com.juce.tests.echo"},
                                         AAX_eStemFormat_Stereo,
                                         AAX_eStemFormat_Stereo);
    const auto& list = host.plugin().parameters();
    auto ids = registeredIds(*host.adapter);
    check(ids.size() == 2);
    check(!ids.empty() && ids.back() == "MasterBypassID");
    check(masterBypassOf(*host.adapter) == "MasterBypassID");
    check(list.bypassIndex() == 1 && list.entry(1).addedBypass);

    // Past the 480-sample crossfade: nothing to delay, so silence.
    check(host.hostWrites(list[1], 1.0) == AAX_SUCCESS);

    for (auto b = 0; b < 10; ++b)
        host.render(blockSize);

    check(host.output(0, 0) == 0.f);
    check(host.output(1, blockSize - 1) == 0.f);
};

struct JuceIdsParams : ParameterGroup
{
    JuceIdsParams() { add(level, longest, accented, hidden); }

    FloatParam level {"Level", 0.f, 1.f, 0.5f, {.id = "level", .aaxId = "Lvl"}};
    FloatParam longest {
        "Longest", 0.f, 1.f, 0.5f, {.id = "abcdefghijklmnopqrstuvwxyz01234"}};

    // Twenty two-byte characters: within JUCE's 31, past the SDK's 31 bytes.
    FloatParam accented {"Accented",
                         0.f,
                         1.f,
                         0.5f,
                         {.id = "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
                                "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
                                "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
                                "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"}};
    FloatParam hidden {
        "Hidden", 0.f, 1.f, 0.5f, {.id = "hidden", .automatable = false}};
};

struct JuceIdsPlugin : StatePlugin<State<JuceIdsParams>>
{
    std::string_view name() const override { return "Ids"; }

    void prepare(const ProcessSpec&) override {}
    void process(ProcessContext&) noexcept override {}
};

ModuleDescription juceIdsModule(IdScheme scheme)
{
    auto module = ModuleDescription {};
    module.vendor = "JUCE Tests";
    module.manufacturerCode = "Juce";
    module.plugins.add({.name = "Ids",
                        .pluginCode = "Idss",
                        .create = createPlugin<JuceIdsPlugin>,
                        .idScheme = scheme});
    return module;
}

auto tJuceIdRules = test("AAX/aJuceIdIsItsOverrideCutAsTheSDKKeepsIt") = []
{
    auto module = juceIdsModule(IdScheme::JUCE);
    auto host = AdapterHost<JuceIdsPlugin>(&module,
                                           juceBundleId,
                                           juceBundleId,
                                           AAX_eStemFormat_Stereo,
                                           AAX_eStemFormat_Stereo);
    auto& params = host.plugin().params;

    // The SDK keeps an AAX_CParamID's first 31 bytes, so a JUCE build of this
    // plugin registered the accented id as fifteen characters and a half.
    auto accented = std::string(params.accented.id());
    check(accented.size() == 40);
    auto cut = accented.substr(0, 31);

    check(registeredIds(*host.adapter)
          == std::vector<std::string> {"Lvl",
                                       "abcdefghijklmnopqrstuvwxyz01234",
                                       cut,
                                       "hidden",
                                       "MasterBypassID"});
    check(host.idOf(params.accented) == cut);

    check(hostWritesId(*host.adapter, "Lvl", 0.125) == AAX_SUCCESS);
    check(near(params.level.get(), 0.125f));
    check(hostWritesId(*host.adapter, cut.c_str(), 0.875) == AAX_SUCCESS);
    check(near(params.accented.get(), 0.875f));

    // Not automatable, yet registered, as JUCE registers every parameter.
    check(!isAutomatable(*host.adapter, "hidden"));
    check(isAutomatable(*host.adapter, "Lvl"));
    check(hostWritesId(*host.adapter, "hidden", 0.25) == AAX_SUCCESS);
    check(near(params.hidden.get(), 0.25f));

    // MakeASound's scheme still leaves it out.
    auto native = juceIdsModule(IdScheme::Native);
    auto nativeHost = AdapterHost<JuceIdsPlugin>(&native,
                                                 juceBundleId,
                                                 "com.juce.tests.Idss",
                                                 AAX_eStemFormat_Stereo,
                                                 AAX_eStemFormat_Stereo);
    check(registeredIds(*nativeHost.adapter).size() == 4);
    check(nativeHost.adapter->indexOf(
              nativeHost.idOf(nativeHost.plugin().params.hidden).c_str())
          == -1);
};

auto tJuceLegacyIds = test("AAX/theLegacySchemesIdsAreTheIndices") = []
{
    auto host = AdapterHost<FixturePlugin>(JuceEffect {"com.juce.tests.legacy"});
    auto& params = host.plugin().params;

    check(registeredIds(*host.adapter)
          == std::vector<std::string> {
              "0", "1", "2", "3", "4", "5", "6", "MasterBypassID"});
    check(masterBypassOf(*host.adapter) == "MasterBypassID");

    check(hostWritesId(*host.adapter, "4", 0.5) == AAX_SUCCESS);
    check(near(params.env.attack.getNormalized(), 0.5));
};

std::set<uint32_t> nativeIdsOf(const FakeEffect& effect)
{
    auto ids = std::set<uint32_t> {};

    for (auto* component: effect.components)
        ids.insert(uint32_t(component->property(AAX_eProperty_PlugInID_Native)));

    return ids;
}

auto tJuceEffects = test("AAX/aJuceSchemesEffectAndNativeIdsAreJuces") = []
{
    const auto& module = juceModule();
    auto collection = FakeCollection {};
    check(Format::describeEffects(collection, module, juceBundleId, "JUCE Package")
          == AAX_SUCCESS);
    check(collection.effects.size() == 4);

    // JucePlugin_AAXIdentifier defaults to the bundle id alone; an override
    // names the rest.
    auto* fixture = collection.effect("com.juce.tests");
    auto* gain = collection.effect("com.juce.tests.gain");
    auto* echo = collection.effect("com.juce.tests.echo");
    check(fixture != nullptr && gain != nullptr && echo != nullptr);
    check(collection.effect("com.juce.tests.Fixt") == nullptr);

    // AAXClientExtensions::getPluginIDForMainBusConfig: 'jcaa' plus each
    // side's channel-set index.
    check(nativeIdsOf(*fixture) == std::set<uint32_t> {FourCC("jccc").toUint32()});
    check(nativeIdsOf(*gain)
          == std::set<uint32_t> {FourCC("jcbb").toUint32(),
                                 FourCC("jccc").toUint32()});
    check(nativeIdsOf(*echo) == std::set<uint32_t> {FourCC("jcac").toUint32()});

    // The plugin is found by the effect id the host names.
    check(Format::findPlugin(module, juceBundleId, "com.juce.tests")
          == &module.plugins[0]);
    check(Format::findPlugin(module, juceBundleId, "com.juce.tests.echo")
          == &module.plugins[2]);
    check(Format::findPlugin(module, juceBundleId, "com.juce.tests.Fixt")
          == nullptr);

    auto native = describeModule();
    check(Format::findPlugin(native, bundleId, "com.makeasound.tests.Echo")
          == &native.plugins[1]);
    check(Format::findPlugin(native, bundleId, "com.makeasound.tests") == nullptr);

    // The description's hook wins over either derivation.
    auto hooked = juceIdsModule(IdScheme::JUCE);
    hooked.plugins[0].aaxNativeId = [](const AAXStems& stems)
    { return 1000u + static_cast<uint32_t>(stems.index); };

    auto hookedCollection = FakeCollection {};
    check(Format::describeEffects(
              hookedCollection, hooked, juceBundleId, "JUCE Package")
          == AAX_SUCCESS);
    auto* ids = hookedCollection.effect("com.juce.tests");
    check(ids != nullptr);
    check(nativeIdsOf(*ids) == std::set<uint32_t> {1002u});
};

auto tJuceChunkUnderJuce = test("AAX/aJuceChunkRestoresAJuceSchemePlugin") = []
{
    auto target = AdapterHost<FixturePlugin>(JuceEffect {});
    auto chunk = chunkOf(Format::juceChunkId, JuceFixtures::blob());

    check(target.adapter->SetChunk(Format::juceChunkId, &chunk.get())
          == AAX_SUCCESS);

    auto& params = target.plugin().params;
    check(target.plugin().origin == ForeignOrigin::JuceAAX);
    check(JuceFixtures::holdsFixtureValues(params));
    check(target.idOf(params.cutoff) == "cutoff");
    check(near(target.hostValue(params.cutoff), params.cutoff.getNormalized()));
    check(near(target.hostValue(params.mode), 1.0));
};

// The SDK's controls chunk as AAX_CChunkDataParser writes it: the version
// 0x01010101, then per value "d_", the AAX id, a NUL, zeroes to a four-byte
// boundary and the double big-endian. JUCE's build leaves one beside 'juce'
// holding each AAX_CParameter<float>'s value, which over its 0..1 linear taper is
// the normalized value as a float, every parameter but the master bypass.
std::string controlsChunkBytes(
    std::initializer_list<std::pair<std::string_view, double>> values)
{
    auto bytes = std::string("\x01\x01\x01\x01", 4);

    for (auto [name, value]: values)
    {
        bytes += "d_";
        bytes += name;
        bytes += '\0';

        while (bytes.size() % 4 != 0)
            bytes += '\0';

        auto bits = std::bit_cast<uint64_t>(value);

        for (auto shift = 56; shift >= 0; shift -= 8)
            bytes += static_cast<char>((bits >> shift) & 0xff);
    }

    return bytes;
}

auto tControlsUnderJuce =
    test("AAX/aJuceBuildsControlsChunkRestoresAJuceSchemePlugin") = []
{
    auto values = {std::pair<std::string_view, double> {"cutoff", double(0.25f)},
                   {"mode", 1.0},
                   {"enabled", 0.0},
                   {"voices", double(0.6f)},
                   {"attack", double(0.05f)},
                   {"tone&\xc3\xa9\"<>", double(0.75f)},
                   {"gone", 0.5},
                   {"MasterBypassID", 1.0}};
    auto bytes = controlsChunkBytes(values);

    // The same bytes the SDK's own writer gives.
    auto parser = AAX_CChunkDataParser {};

    for (auto [name, value]: values)
        parser.AddDouble(std::string(name).c_str(), value);

    auto written = Chunk {};
    written.storage.resize(sizeof(AAX_SPlugInChunk) + parser.GetChunkDataSize());
    check(parser.GetChunkData(&written.get()) == 0);
    check(std::string_view(written.get().fData,
                           static_cast<size_t>(written.get().fSize))
          == bytes);

    auto chunk = chunkOf(Format::controlsChunkId, bytes);
    auto target = AdapterHost<FixturePlugin>(JuceEffect {});
    check(target.adapter->SetChunk(Format::controlsChunkId, &chunk.get())
          == AAX_SUCCESS);

    auto& params = target.plugin().params;
    check(near(params.cutoff.getNormalized(), 0.25));
    check(params.mode.getIndex() == 2);
    check(!params.enabled.isOn());
    check(near(params.voices.getNormalized(), 0.6));
    check(near(params.env.attack.getNormalized(), 0.05));
    check(near(params.tone.get(), 0.75f));
    check(near(target.hostValue(params.cutoff), 0.25));

    // The SDK leaves the master bypass out of a load as out of a save.
    check(JuceFixtures::addedBypassOf(target.plugin()) == 0.f);

    // Under MakeASound's ids the same chunk names nothing.
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto native = AdapterHost<FixturePlugin>("Gain");
    check(native.adapter->SetChunk(Format::controlsChunkId, &chunk.get())
          == AAX_SUCCESS);
    check(JuceFixtures::holdsDefaults(native.plugin().params));
};

// Buffer-aligned automation: a value GenerateCoefficients stamps with an
// automation timestamp waits in the queue for the buffer its state number is
// delivered in, and lands there at offset 0.

using AutomationHost = AdapterHost<AutomationPlugin>;

// What each process() of a block saw: its changes and the amount.
struct SliceRecorder : AutomationPlugin
{
    struct Slice
    {
        int changes = 0;
        float amount = 0.f;
    };

    void process(ProcessContext& context) noexcept override
    {
        AutomationPlugin::process(context);

        if (numSlices < static_cast<int>(slices.size()))
            slices[static_cast<size_t>(numSlices++)] = {numChanges, amountSeen};
    }

    std::array<Slice, 8> slices {};
    int numSlices = 0;
};

void renderBoth(AutomationHost& a, AutomationHost& b, int frames)
{
    a.numSamples = frames;
    b.numSamples = frames;
    Format::AlgorithmContext* instances[] = {&a.context, &b.context};
    Format::processProc(instances, instances + 2);
}

auto tAligned = test("AAX/anAutomatedWriteWaitsForTheBufferItWasStampedFor") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;

    check(host.automate(amount, 0.8) == AAX_SUCCESS);
    check(amount.getNormalized() == 0.f);
    check(near(host.hostValue(amount), 0.8));
    check(host.controller.numPackets == 1);
    check(host.controller.lastPacket.field
          == AAX_FIELD_INDEX(Format::AlgorithmContext, parameterState));

    host.render(blockSize);
    check(plugin.amountSeen == 0.f && plugin.numChanges == 0);

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.8));
    check(plugin.numChanges == 1);

    const auto& change = plugin.changes[0];
    check(change.index == amount.index() && change.sampleOffset == 0);
    check(near(change.value, 0.8) && change.previousValue == 0.f);
    check(change.rampSamples == 0);

    host.render(blockSize);
    check(plugin.numChanges == 0);
};

auto tBundles = test("AAX/bundlesApplyInOrderUpToTheDeliveredState") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;

    host.automate(amount, 0.2, 1000);
    auto first = host.lastPosted();
    host.automate(amount, 0.4, 1100);
    auto second = host.lastPosted();
    host.automate(amount, 0.6, 1200);
    check(first < second && second < host.lastPosted());

    host.deliveredState = second;
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.4));
    check(plugin.numChanges == 2);
    check(near(plugin.changes[0].value, 0.2) && near(plugin.changes[1].value, 0.4));
    check(near(plugin.changes[1].previousValue, 0.2));

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.6) && plugin.numChanges == 1);
};

auto tStuck = test("AAX/aLateOrStuckDeliveryMovesOnlyAlignment") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;

    host.automate(amount, 0.3);
    host.deliveredState = host.lastPosted() + 100;
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.3));

    // Never delivered: the timer lands it once nothing has been taken for long
    // enough, and the host's value is never pushed back meanwhile.
    host.automate(amount, 0.7);
    host.deliveredState = 0;
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.3));

    // Within the default second, nothing lands.
    host.adapter->TimerWakeup();
    host.adapter->TimerWakeup();
    check(near(amount.getNormalized(), 0.3));
    check(near(host.hostValue(amount), 0.7));

    host.adapter->setStallThreshold({});
    host.adapter->TimerWakeup();
    check(near(amount.getNormalized(), 0.7));
    check(near(host.hostValue(amount), 0.7));

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.7) && plugin.numChanges == 0);
};

auto tNullPort = test("AAX/aNullStatePortAppliesAtTheNextBlock") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    host.context.parameterState = nullptr;

    host.automate(host.plugin().params.amount, 0.5);
    check(host.plugin().params.amount.getNormalized() == 0.f);
    host.render(blockSize);
    check(near(host.plugin().amountSeen, 0.5) && host.plugin().numChanges == 1);
};

auto tNoTimestamp = test("AAX/anUnimplementedTimestampWritesImmediately") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    host.controller.timestampImplemented = false;

    host.automate(host.plugin().params.amount, 0.5);
    check(near(host.plugin().params.amount.getNormalized(), 0.5));
    check(host.controller.numPackets == 0);
};

auto tSuperseded = test("AAX/anImmediateWriteSupersedesQueuedAutomation") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;

    host.automate(amount, 0.2);
    host.hostWrites(amount, 0.9);
    check(near(amount.getNormalized(), 0.9));

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.9) && plugin.numChanges == 0);
};

auto tLoadDrops = test("AAX/aChunkLoadDropsQueuedAutomation") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto source = AutomationHost("Gain");
    source.plugin().params.amount.setValue(0.6f);
    auto chunk = saveChunk(source);

    auto host = AutomationHost("Gain");
    auto& amount = host.plugin().params.amount;
    host.automate(amount, 0.2);
    check(host.adapter->SetChunk(Format::chunkId, &chunk.get()) == AAX_SUCCESS);
    check(near(amount.getNormalized(), 0.6));
    check(near(host.hostValue(amount), 0.6));

    host.deliverLatest();
    host.render(blockSize);
    check(near(host.plugin().amountSeen, 0.6) && host.plugin().numChanges == 0);
};

// What playback trades: a save before the buffer keeps the value applied.
auto tSaveApplied = test("AAX/aSaveBeforeItsBufferSavesTheAppliedValue") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& amount = host.plugin().params.amount;
    host.automate(amount, 0.8);

    auto early = saveChunk(host);
    host.deliverLatest();
    host.render(blockSize);
    auto late = saveChunk(host);

    auto target = AutomationHost("Gain");
    auto& loaded = target.plugin().params.amount;
    check(target.adapter->SetChunk(Format::chunkId, &early.get()) == AAX_SUCCESS);
    check(loaded.getNormalized() == 0.f);
    check(target.adapter->SetChunk(Format::chunkId, &late.get()) == AAX_SUCCESS);
    check(near(loaded.getNormalized(), 0.8));
};

auto tNoEcho = test("AAX/hostAutomationIsNeverMirroredBack") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;

    host.automate(amount, 0.4);
    host.deliverLatest();
    host.render(blockSize);

    auto values = host.controller.currentValues;
    host.adapter->TimerWakeup();
    check(host.controller.currentValues == values);
    check(near(host.hostValue(amount), 0.4));

    // The host is ahead of the buffer: nothing stale goes back to it.
    host.automate(amount, 0.5);
    auto applied = host.lastPosted();
    host.automate(amount, 0.9);
    host.deliveredState = applied;
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.5));

    host.adapter->TimerWakeup();
    plugin.notifyHostParameterValuesChanged();
    check(near(host.hostValue(amount), 0.9));

    // Nor a value the host wrote that no GenerateCoefficients has landed yet.
    auto& level = plugin.params.level;
    host.controller.generates = false;
    host.hostWrites(level, 0.1);
    plugin.notifyHostParameterValuesChanged();
    check(near(level.getNormalized(), 0.5));
    check(near(host.hostValue(level), 0.1));
};

auto tPluginMove = test("AAX/aPluginMoveIsStillMirroredWhileOthersAreQueued") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& params = host.plugin().params;

    host.automate(params.amount, 0.4);
    params.level.setValue(0.25f);
    host.adapter->TimerWakeup();
    check(near(host.hostValue(params.level), 0.25));
    check(near(host.hostValue(params.amount), 0.4));
    check(params.amount.getNormalized() == 0.f);
};

auto tHeldQueue = test("AAX/aHeldParameterDropsDeliveredAutomation") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;
    auto& listener = *plugin.hostEditListener();

    listener.beginParameterEdit(amount.index());
    host.automate(amount, 0.7);
    host.deliverLatest();
    host.render(blockSize);
    check(amount.getNormalized() == 0.f && plugin.numChanges == 0);

    listener.endParameterEdit(amount.index());
    host.render(blockSize);
    check(plugin.amountSeen == 0.f);
};

auto tSliced = test("AAX/aSlicedBlockTakesItsChangesInTheFirstSlice") = []
{
    auto standIn = ScopedStandIn<SliceRecorder>(Module::gainStandIn);
    auto host = AdapterHost<SliceRecorder>("Gain");
    auto& plugin = host.plugin();

    host.automate(plugin.params.amount, 0.6);
    host.deliverLatest();
    host.render(2500);

    check(plugin.numSlices == 3);
    check(plugin.slices[0].changes == 1 && near(plugin.slices[0].amount, 0.6));
    check(plugin.slices[1].changes == 0 && near(plugin.slices[1].amount, 0.6));
    check(plugin.slices[2].changes == 0 && near(plugin.slices[2].amount, 0.6));
};

auto tOverflow = test("AAX/aFullQueueLandsTheValueEarlyNotNever") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;

    for (auto i = 0; i < Format::Adapter::queueCapacity; ++i)
        host.automate(amount, i % 2 == 0 ? 0.75 : 0.25);

    check(host.adapter->queueOverflows() == 0);
    check(amount.getNormalized() == 0.f);

    host.automate(amount, 0.5);
    check(host.adapter->queueOverflows() == 1);
    check(near(amount.getNormalized(), 0.5));

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.5) && plugin.numChanges == 0);

    // A refused packet lands its values too.
    host.controller.failPackets = true;
    host.automate(plugin.params.level, 0.9);
    check(host.adapter->queueOverflows() == 2);
    check(near(plugin.params.level.getNormalized(), 0.9));
};

auto tTwoInstances = test("AAX/twoInstancesKeepTheirOwnQueues") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto a = AutomationHost("Gain");
    auto b = AutomationHost("Gain");

    a.automate(a.plugin().params.amount, 0.3);
    b.automate(b.plugin().params.amount, 0.6);
    a.deliverLatest();

    renderBoth(a, b, blockSize);
    check(near(a.plugin().amountSeen, 0.3) && b.plugin().amountSeen == 0.f);

    b.deliverLatest();
    renderBoth(a, b, blockSize);
    check(near(b.plugin().amountSeen, 0.6) && a.plugin().numChanges == 0);
};

auto tLatencyQueued = test("AAX/anAutomatedLatencyParameterNotifiesOnTheTimer") = []
{
    auto standIn = ScopedStandIn<LatencyPlugin>(Module::gainStandIn);
    auto host = AdapterHost<LatencyPlugin>("Gain");
    auto& latency = host.plugin().params.latency;
    auto calls = host.controller.latencyCalls;

    host.automate(latency, latency.toNormalized(128.f));
    host.deliverLatest();
    host.render(blockSize);
    check(near(latency.getValue(), 128.f, 1e-2));
    check(host.controller.latencyCalls == calls);

    host.adapter->TimerWakeup();
    check(host.controller.latency == 128);
    check(host.controller.latencyCalls == calls + 1);
};

auto tBypassQueued = test("AAX/automatedBypassWaitsForItsBuffer") = []
{
    auto host = AdapterHost<GainPlugin>("Gain");
    auto& bypass = host.plugin().params.bypass;

    host.automate(bypass, 1.0);
    check(!bypass.isOn());
    host.deliverLatest();
    host.render(blockSize);
    check(bypass.isOn());
};

auto tSettleDirty = test("AAX/aDirtyValueWithNoGenerateCoefficientsIsSettled") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& level = host.plugin().params.level;

    host.controller.generates = false;
    host.hostWrites(level, 0.1);
    check(near(level.getNormalized(), 0.5));

    host.adapter->setStallThreshold({});
    host.adapter->TimerWakeup();
    host.adapter->TimerWakeup();
    check(near(level.getNormalized(), 0.1));
    check(near(host.hostValue(level), 0.1));
};

auto tNoSettleWhileTaking = test("AAX/theWatchdogWaitsWhileBuffersTakeValues") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& amount = plugin.params.amount;
    host.adapter->setStallThreshold({});

    host.automate(amount, 0.2);
    auto first = host.lastPosted();
    host.automate(amount, 0.4);
    auto second = host.lastPosted();
    host.automate(amount, 0.6);

    host.deliveredState = first;
    host.render(blockSize);
    host.adapter->TimerWakeup();
    check(near(amount.getNormalized(), 0.2));

    host.deliveredState = second;
    host.render(blockSize);
    host.adapter->TimerWakeup();
    check(near(amount.getNormalized(), 0.4));

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.6) && plugin.numChanges == 1);
};

auto tJuceDrops = test("AAX/aJuceChunkLoadSupersedesQueuedAutomation") = []
{
    auto standIn = ScopedStandIn<FixturePlugin>(Module::gainStandIn);
    auto host = AdapterHost<FixturePlugin>("Gain");
    auto& cutoff = host.plugin().params.cutoff;
    auto chunk = chunkOf(Format::juceChunkId, JuceFixtures::blob());

    host.automate(cutoff, 0.9);
    check(host.adapter->SetChunk(Format::juceChunkId, &chunk.get()) == AAX_SUCCESS);
    check(JuceFixtures::holdsFixtureValues(host.plugin().params));

    host.deliverLatest();
    host.render(blockSize);
    check(JuceFixtures::holdsFixtureValues(host.plugin().params));
    check(near(host.hostValue(cutoff), cutoff.getNormalized()));
};

// The controls chunk's values come back as host writes of their own: the load
// itself drops nothing the host queued.
auto tControlsKeep = test("AAX/aControlsChunkLoadKeepsQueuedAutomation") = []
{
    auto source = AdapterHost<GainPlugin>("Gain");
    auto size = uint32_t {};
    check(source.adapter->AAX_CEffectParameters::GetChunkSize(
              Format::controlsChunkId, &size)
          == AAX_SUCCESS);

    auto chunk = Chunk {};
    chunk.storage.resize(sizeof(AAX_SPlugInChunk) + size);
    chunk.get().fSize = static_cast<int32_t>(size);
    check(source.adapter->AAX_CEffectParameters::GetChunk(Format::controlsChunkId,
                                                          &chunk.get())
          == AAX_SUCCESS);

    auto host = AdapterHost<GainPlugin>("Gain");
    auto& gain = host.plugin().params.gain;
    host.automate(gain, 0.4);
    host.controller.echo = false;
    check(host.adapter->SetChunk(Format::controlsChunkId, &chunk.get())
          == AAX_SUCCESS);

    host.deliverLatest();
    host.render(blockSize);
    check(near(gain.getNormalized(), 0.4));
};

auto tPartialOverflow = test("AAX/aBundleThatOverflowsLandsOnlyWhatDidNotFit") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& params = plugin.params;

    for (auto i = 0; i < Format::Adapter::queueCapacity - 1; ++i)
        host.automate(params.amount, i % 2 == 0 ? 0.75 : 0.25);

    // One bundle of three, one place left: the first fits, the others land.
    host.controller.automationTimestamp = 5000;
    host.controller.generates = false;
    host.hostWrites(params.amount, 0.1);
    host.hostWrites(params.level, 0.9);
    host.hostWrites(params.mode, 1.0);
    host.adapter->GenerateCoefficients();
    host.controller.automationTimestamp = 0;

    check(host.adapter->queueOverflows() == 2);
    check(params.amount.getNormalized() == 0.f);
    check(near(params.level.getNormalized(), 0.9));
    check(params.mode.getIndex() == 4);

    host.deliverLatest();
    host.render(blockSize);
    check(near(plugin.amountSeen, 0.1));
    check(near(params.level.getNormalized(), 0.9) && params.mode.getIndex() == 4);
};

auto tHeldNoEcho = test("AAX/aHeldParametersDroppedAutomationIsNotEchoed") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& amount = host.plugin().params.amount;
    auto& listener = *host.plugin().hostEditListener();

    listener.beginParameterEdit(amount.index());
    host.automate(amount, 0.7);
    host.deliverLatest();
    host.render(blockSize);

    auto values = host.controller.currentValues;
    host.adapter->TimerWakeup();
    listener.endParameterEdit(amount.index());
    host.adapter->TimerWakeup();
    check(host.controller.currentValues == values);
    check(amount.getNormalized() == 0.f);
    check(near(host.hostValue(amount), 0.7));
};

auto tSteppedNoEcho = test("AAX/aSteppedParametersAutomationLandsSnapped") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& plugin = host.plugin();
    auto& mode = plugin.params.mode;

    host.automate(mode, 0.3);
    host.deliverLatest();
    host.render(blockSize);
    check(plugin.numChanges == 1 && near(plugin.changes[0].value, 0.25));
    check(mode.getIndex() == 1);

    auto values = host.controller.currentValues;
    host.adapter->TimerWakeup();
    check(host.controller.currentValues == values);
    check(near(host.hostValue(mode), 0.3));
};

auto tFailedLoad = test("AAX/aChunkThatLoadsNothingKeepsTheHostsValues") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& params = host.plugin().params;

    host.automate(params.amount, 0.7);
    host.controller.generates = false;
    host.hostWrites(params.level, 0.2);

    auto garbage = chunkOf(Format::chunkId, "not a document");
    host.adapter->SetChunk(Format::chunkId, &garbage.get());

    check(near(params.amount.getNormalized(), 0.7));
    check(near(params.level.getNormalized(), 0.2));
    check(near(host.hostValue(params.amount), 0.7));
    check(near(host.hostValue(params.level), 0.2));
};

auto tSaveDirty = test("AAX/aSaveOrCompareRightAfterAWriteSeesIt") = []
{
    auto standIn = ScopedStandIn<AutomationPlugin>(Module::gainStandIn);
    auto host = AutomationHost("Gain");
    auto& amount = host.plugin().params.amount;
    auto before = saveChunk(host);

    host.controller.generates = false;
    host.hostWrites(amount, 0.6);

    auto equal = AAX_CBoolean {true};
    check(host.adapter->CompareActiveChunk(&before.get(), &equal) == AAX_SUCCESS);
    check(!equal);
    check(near(amount.getNormalized(), 0.6));

    host.hostWrites(amount, 0.8);
    auto saved = saveChunk(host);
    auto target = AutomationHost("Gain");
    check(target.adapter->SetChunk(Format::chunkId, &saved.get()) == AAX_SUCCESS);
    check(near(target.plugin().params.amount.getNormalized(), 0.8));
};

// Aux bus b holds 10 * b; the main output keeps the input.
struct MultiOutPlugin : Plugin
{
    static constexpr int numOutputs = 6;

    std::string_view name() const override { return "MultiOut"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::stereoInOut();
        layout.outputs.add({"Kick", 2, false});
        layout.outputs.add({"Snare", 1, false});
        layout.outputs.add({"Surround", 4, false});
        layout.outputs.add({"Toms", 2, false, false});
        layout.outputs.add({"", 1, false});
        return layout;
    }

    bool acceptsLayout(const BusLayout& proposed) const override
    {
        return proposed.outputs.size() == numOutputs
               && proposed.getMainInputChannels()
                      == proposed.getMainOutputChannels();
    }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        for (auto bus = 0; bus < context.outputs.size() && bus < numOutputs; ++bus)
        {
            auto& buffer = context.outputs[bus];
            widths[bus] = buffer.getNumChannels();

            for (auto ch = 0; ch < buffer.getNumChannels(); ++ch)
                if (buffer.getChannelPointers()[ch] == nullptr)
                    ++nullChannels;

            if (bus > 0)
                buffer.fill(10.f * static_cast<float>(bus));
        }
    }

    std::array<int, numOutputs> widths {};
    int nullChannels = 0;
};

BusLayout withOutputs(std::initializer_list<int> widths)
{
    auto layout = BusLayout::stereoInOut();
    layout.outputs.clear();

    for (auto width: widths)
        layout.outputs.add({"Out", width, layout.outputs.empty(), false});

    return layout;
}

auto tAuxStemsMainOnly = test("AAX/aMainOnlyLayoutHasNoAuxStemsAndIsUnchanged") = []
{
    auto declared = BusLayout::stereoInOut();
    check(Format::auxOutputStems(declared).empty());

    auto layout = Format::layoutFor(
        declared, {AAX_eStemFormat_Mono, AAX_eStemFormat_Mono});
    check(layout.has_value());
    check(layout->outputs.size() == 1);
    check(layout->getMainInputChannels() == 1);
    check(layout->getMainOutputChannels() == 1);
};

auto tAuxStemsStereo = test("AAX/eachMonoOrStereoAuxBusIsAStemInOrder") = []
{
    using Stem = Format::AuxStem;

    check(Format::auxOutputStems(withOutputs({2, 2, 2}))
          == Vector<Stem> {{1, AAX_eStemFormat_Stereo}, {2, AAX_eStemFormat_Stereo}});

    // Pro Tools carries only mono and stereo aux stems; the rest are skipped.
    check(Format::auxOutputStems(withOutputs({1, 4, 1, 0, 2, 6}))
          == Vector<Stem> {{2, AAX_eStemFormat_Mono}, {4, AAX_eStemFormat_Stereo}});
};

auto tAuxStemsLimit = test("AAX/auxStemsStopAtProTools256ChannelLimit") = []
{
    auto layout = withOutputs({2});

    for (auto bus = 0; bus < 200; ++bus)
        layout.outputs.add({"Aux", 2, false});

    layout.outputs.add({"Last", 1, false});

    auto stems = Format::auxOutputStems(layout);
    auto total = 2;

    for (const auto& stem: stems)
        total += Format::channelCount(stem.format);

    // 127 stereo stems fill it to 256; the mono one no longer fits either.
    check(stems.size() == 127);
    check(total == 256);
};

auto tAuxStemsActive = test("AAX/layoutForMarksTheStemBusesActive") = []
{
    auto declared = withOutputs({2, 2, 4, 1});
    auto layout = Format::layoutFor(
        declared, {AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo});

    check(layout.has_value());
    check(layout->outputs.size() == 4);
    check(layout->outputs[1].activeByDefault);
    check(!layout->outputs[2].activeByDefault);
    check(layout->outputs[2].numChannels == 4);
    check(layout->outputs[3].activeByDefault);
    check(layout->outputs[3].numChannels == 1);

    // A bus no stem carries is off even when declared on: the host feeds none.
    declared.outputs[2].activeByDefault = true;
    layout = Format::layoutFor(
        declared, {AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo});
    check(layout.has_value() && !layout->outputs[2].activeByDefault);
};

auto tAuxStemsDescribed = test("AAX/eachComponentDescribesTheAuxStems") = []
{
    // A main-only plugin describes none. Held: the components live in it.
    {
        auto mainOnly = describeTestModule();

        for (auto* component:
             mainOnly.effect("com.makeasound.tests.Gain")->components)
            check(component->auxStems.empty());
    }

    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    auto collection = describeTestModule();
    auto& components = collection.effect("com.makeasound.tests.Gain")->components;

    check(stemIndicesOf(*collection.effect("com.makeasound.tests.Gain"), "Gain")
          == std::set<int> {0, 2});

    for (auto* component: components)
    {
        auto& stems = component->auxStems;
        check(stems.size() == 4);

        if (stems.size() != 4)
            continue;

        check(stems[0].format == AAX_eStemFormat_Stereo && stems[0].name == "Kick");
        check(stems[1].format == AAX_eStemFormat_Mono && stems[1].name == "Snare");
        check(stems[2].format == AAX_eStemFormat_Stereo && stems[2].name == "Toms");
        check(stems[3].format == AAX_eStemFormat_Mono
              && stems[3].name == "Aux 5");
    }

    // Each component's record: bus, width and first channel after the main's.
    using Accepted = Format::AcceptedAuxStem;
    auto id = std::string(effectIdFor("Gain"));
    auto multiOut = MultiOutPlugin {};

    for (auto format: {AAX_eStemFormat_Mono, AAX_eStemFormat_Stereo})
    {
        auto main = Format::channelCount(format);
        check(Format::acceptedAuxStems(id, multiOut, format, format)
              == Vector<Accepted> {{1, 2, main + 0},
                                   {2, 1, main + 2},
                                   {4, 2, main + 3},
                                   {5, 1, main + 5}});
    }

    check(Format::acceptedAuxStems(
              id, multiOut, AAX_eStemFormat_Mono, AAX_eStemFormat_Stereo)
              .empty());

    // Nor do they apply to another class under the same effect id.
    check(Format::acceptedAuxStems(
              id, GainPlugin {}, AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo)
              .empty());
};

// Host channels: main, then Kick L/R, Snare, Toms L/R and the unnamed mono one.
void checkAuxChannels(AdapterHost<MultiOutPlugin>& host, int main, int sample)
{
    check(near(host.output(main + 0, sample), 10.f));
    check(near(host.output(main + 1, sample), 10.f));
    check(near(host.output(main + 2, sample), 20.f));
    check(near(host.output(main + 3, sample), 40.f));
    check(near(host.output(main + 4, sample), 40.f));
    check(near(host.output(main + 5, sample), 50.f));
}

auto tAuxStemsRender = test("AAX/auxBusesRenderIntoTheChannelsAfterTheMainStem") = []
{
    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    describeTestModule();

    for (auto format: {AAX_eStemFormat_Stereo, AAX_eStemFormat_Mono})
    {
        auto host = AdapterHost<MultiOutPlugin>("Gain", format, format);
        auto main = Format::channelCount(format);

        host.addAuxChannels(6);
        host.fillInputs(0.5f);
        host.fillOutputs(9.f);
        host.render(blockSize);

        auto& plugin = host.plugin();
        check(plugin.widths == std::array<int, 6> {main, 2, 1, 4, 2, 1});
        check(plugin.nullChannels == 0);

        for (auto ch = 0; ch < main; ++ch)
            check(near(host.output(ch, blockSize - 1), 0.5f));

        checkAuxChannels(host, main, 0);
        checkAuxChannels(host, main, blockSize - 1);

        // Past the maximum block, each slice writes at its own offset.
        host.fillOutputs(9.f);
        host.render(2500);
        checkAuxChannels(host, main, 2499);
        check(near(host.output(0, 2499), 0.5f));
    }
};

auto tAuxStemsRefused = test("AAX/aHostWithNoAuxOutputsGetsNoAuxWrites") = []
{
    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    auto refusing = FakeCollection {};
    refusing.refuseAuxStems = true;

    check(Format::describeEffects(refusing, describeModule(), bundleId, "Test")
          == AAX_SUCCESS);

    auto id = effectIdFor("Gain");
    auto multiOut = MultiOutPlugin {};
    check(Format::acceptedAuxStems(
              id, multiOut, AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo)
              .empty());

    {
        auto host = AdapterHost<MultiOutPlugin>("Gain");
        host.addAuxChannels(6);
        host.fillInputs(0.5f);
        host.fillOutputs(9.f);
        host.render(blockSize);

        // The plugin still sees every bus at its width, over scratch.
        check(host.plugin().widths == std::array<int, 6> {2, 2, 1, 4, 2, 1});
        check(host.plugin().nullChannels == 0);
        check(near(host.output(1, 0), 0.5f));

        for (auto ch = 2; ch < 8; ++ch)
            check(near(host.output(ch, 0), 9.f));

        // The layout the plugin approved at describe, flags and all.
        auto approved = Format::layoutFor(
            MultiOutPlugin {}.getBusLayout(),
            {AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo});
        const auto& live = host.wrapper().busLayout();

        check(approved.has_value()
              && live.outputs.size() == approved->outputs.size());

        for (auto bus = 0; approved && bus < live.outputs.size(); ++bus)
        {
            check(live.outputs[bus].activeByDefault
                  == approved->outputs[bus].activeByDefault);
            check(live.outputs[bus].numChannels
                  == approved->outputs[bus].numChannels);
        }

        check(live.outputs[1].activeByDefault && live.outputs[4].activeByDefault);
    }

    // A later description asks the host again.
    describeTestModule();
    check(!Format::acceptedAuxStems(
               id, multiOut, AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo)
               .empty());
};

auto tAuxStemsPartial = test("AAX/stemsAcceptedBeforeARefusalStillRender") = []
{
    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    auto partial = FakeCollection {};
    partial.auxStemLimits.assign(64, 2);

    check(Format::describeEffects(partial, describeModule(), bundleId, "Test")
          == AAX_SUCCESS);

    // Kick and Snare were accepted; Toms was refused and the last never offered.
    for (auto* component: partial.effect("com.makeasound.tests.Gain")->components)
    {
        check(component->auxStems.size() == 2);
        check(component->auxStemsOffered == 3);
    }

    auto host = AdapterHost<MultiOutPlugin>("Gain");
    host.addAuxChannels(6);
    host.fillInputs(0.5f);
    host.fillOutputs(9.f);
    host.render(blockSize);

    check(host.plugin().widths == std::array<int, 6> {2, 2, 1, 4, 2, 1});
    check(near(host.output(2, 0), 10.f));
    check(near(host.output(3, blockSize - 1), 10.f));
    check(near(host.output(4, 0), 20.f));

    // The host supplies nothing past the accepted stems; nothing is written there.
    for (auto ch = 5; ch < 8; ++ch)
        check(near(host.output(ch, 0), 9.f));

    check(host.wrapper().busLayout().outputs[4].activeByDefault);
};

// Each component's position among every one the collection creates.
int componentOrdinal(const FakeCollection& collection, const FakeComponent* wanted)
{
    auto ordinal = 0;

    for (const auto& effect: collection.created)
        for (const auto& component: effect->created)
        {
            if (component.get() == wanted)
                return ordinal;

            ++ordinal;
        }

    return -1;
}

auto tAuxStemsPerComponent = test("AAX/aRefusalOnOneComponentLeavesTheOthers") = []
{
    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    auto first = describeTestModule();
    auto* mono = first.effect("com.makeasound.tests.Gain")->components.front();
    auto monoOrdinal = componentOrdinal(first, mono);
    check(monoOrdinal >= 0);

    auto mixed = FakeCollection {};
    mixed.auxStemLimits.assign(64, -1);
    mixed.auxStemLimits[static_cast<size_t>(monoOrdinal)] = 0;

    check(Format::describeEffects(mixed, describeModule(), bundleId, "Test")
          == AAX_SUCCESS);

    auto& components = mixed.effect("com.makeasound.tests.Gain")->components;
    check(components.size() == 2 && components[0]->auxStems.empty()
          && components[1]->auxStems.size() == 4);

    {
        auto host =
            AdapterHost<MultiOutPlugin>("Gain", AAX_eStemFormat_Mono, AAX_eStemFormat_Mono);
        host.addAuxChannels(6);
        host.fillOutputs(9.f);
        host.render(blockSize);

        for (auto ch = 1; ch < 7; ++ch)
            check(near(host.output(ch, 0), 9.f));
    }

    auto host = AdapterHost<MultiOutPlugin>("Gain");
    host.addAuxChannels(6);
    host.fillInputs(0.5f);
    host.fillOutputs(9.f);
    host.render(blockSize);
    checkAuxChannels(host, 2, blockSize - 1);
};

auto tAuxStemsMonoLimit = test("AAX/aMonoMainLeaves255ChannelsForAuxStems") = []
{
    auto layout = withOutputs({1});

    for (auto bus = 0; bus < 200; ++bus)
        layout.outputs.add({"Aux", 2, false});

    layout.outputs.add({"Last", 1, false});

    auto stems = Format::auxOutputStems(layout);
    auto total = 1;

    for (const auto& stem: stems)
        total += Format::channelCount(stem.format);

    // 127 stereo stems leave one channel, which the mono bus takes.
    check(stems.size() == 128);
    check(total == 256);
    check(!stems.empty() && stems.back().bus == 201
          && stems.back().format == AAX_eStemFormat_Mono);
};

auto tAuxStemsNull = test("AAX/nullAuxHostChannelsRenderIntoScratch") = []
{
    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    describeTestModule();

    auto host = AdapterHost<MultiOutPlugin>("Gain");
    host.addAuxChannels(6);
    host.fillInputs(0.5f);
    host.fillOutputs(9.f);
    host.outputPointers[3] = nullptr;
    host.outputPointers[4] = nullptr;
    host.render(blockSize);
    host.render(2500);

    check(host.plugin().nullChannels == 0);
    check(host.plugin().widths == std::array<int, 6> {2, 2, 1, 4, 2, 1});
    check(near(host.output(2, 2499), 10.f));
    check(near(host.output(5, 2499), 40.f));
    check(near(host.output(7, 2499), 50.f));
};

// MultiOutPlugin that turns down every layout while `refuse` is set.
struct PickyMultiOut : MultiOutPlugin
{
    static inline auto refuse = false;

    bool acceptsLayout(const BusLayout& proposed) const override
    {
        return !refuse && MultiOutPlugin::acceptsLayout(proposed);
    }
};

auto tAuxStemsNotReady = test("AAX/auxChannelsAreClearedBeforeReady") = []
{
    auto standIn = ScopedStandIn<PickyMultiOut>(Module::gainStandIn);
    PickyMultiOut::refuse = false;
    describeTestModule();

    PickyMultiOut::refuse = true;
    auto host = AdapterHost<PickyMultiOut>(nullptr,
                                           {},
                                           effectIdFor("Gain"),
                                           AAX_eStemFormat_Stereo,
                                           AAX_eStemFormat_Stereo,
                                           sampleRate,
                                           false);
    PickyMultiOut::refuse = false;

    check(host.initResult != AAX_SUCCESS);
    host.addAuxChannels(6);
    host.fillOutputs(9.f);
    host.render(blockSize);

    for (auto ch = 0; ch < 8; ++ch)
        check(near(host.output(ch, blockSize - 1), 0.f));
};

auto tAuxStemsBypassed = test("AAX/auxChannelsAreClearedUnderBypass") = []
{
    auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
    describeTestModule();

    auto host = AdapterHost<MultiOutPlugin>("Gain");
    host.addAuxChannels(6);
    host.fillInputs(0.5f);

    const auto& list = host.plugin().parameters();
    check(list.bypassIndex() >= 0);

    if (list.bypassIndex() < 0)
        return;

    check(host.hostWrites(list[list.bypassIndex()], 1.0) == AAX_SUCCESS);

    // Past the crossfade, then a block the bypass renders alone.
    for (auto b = 0; b < 10; ++b)
        host.render(blockSize);

    host.fillOutputs(9.f);
    host.render(blockSize);

    check(near(host.output(0, 0), 0.5f));

    for (auto ch = 2; ch < 8; ++ch)
        check(near(host.output(ch, blockSize - 1), 0.f));
};

// Aux bus b holds 10 * b.
struct ShiftingMultiOut : Plugin
{
    enum class Shape
    {
        described,
        reshaped,
        trimmed
    };

    static inline auto shape = Shape::described;

    std::string_view name() const override { return "ShiftingMultiOut"; }

    BusLayout getBusLayout() const override
    {
        auto layout = BusLayout::stereoInOut();

        if (shape == Shape::described)
        {
            layout.outputs.add({"A", 2, false});
            layout.outputs.add({"B", 1, false});
        }
        else if (shape == Shape::reshaped)
        {
            layout.outputs.add({"A", 1, false});
            layout.outputs.add({"B", 1, false});
            layout.outputs.add({"C", 2, false});
        }

        return layout;
    }

    bool acceptsLayout(const BusLayout& proposed) const override
    {
        return proposed.getMainInputChannels() == proposed.getMainOutputChannels();
    }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        for (auto bus = 1; bus < context.outputs.size(); ++bus)
            context.outputs[bus].fill(10.f * static_cast<float>(bus));
    }
};

auto tAuxStemsMismatch = test("AAX/aLayoutChangedSinceDescribeBindsNothingOutOfRange") =
    []
{
    auto standIn = ScopedStandIn<ShiftingMultiOut>(Module::gainStandIn);
    ShiftingMultiOut::shape = ShiftingMultiOut::Shape::described;
    describeTestModule();

    // Main pair, then A's two channels and B's one, as the host supplies them.
    {
        ShiftingMultiOut::shape = ShiftingMultiOut::Shape::reshaped;
        auto host = AdapterHost<ShiftingMultiOut>("Gain");
        host.addAuxChannels(3);
        host.fillInputs(0.5f);
        host.fillOutputs(9.f);
        host.render(2500);

        // A changed width, so its stem is cleared; B still matches and renders.
        check(near(host.output(2, 2499), 0.f));
        check(near(host.output(3, 2499), 0.f));
        check(near(host.output(4, 0), 20.f));
        check(near(host.output(4, 2499), 20.f));
        check(host.wrapper().busLayout().outputs.size() == 4);
    }

    {
        ShiftingMultiOut::shape = ShiftingMultiOut::Shape::trimmed;
        auto host = AdapterHost<ShiftingMultiOut>("Gain");
        host.addAuxChannels(3);
        host.fillInputs(0.5f);
        host.fillOutputs(9.f);
        host.render(blockSize);

        check(near(host.output(1, 0), 0.5f));

        for (auto ch = 2; ch < 5; ++ch)
            check(near(host.output(ch, blockSize - 1), 0.f));
    }

    ShiftingMultiOut::shape = ShiftingMultiOut::Shape::described;
};

// Under ASan, a stale record indexes past the host's outputs array here.
auto tAuxStemsOtherPlugin = test("AAX/anotherPluginsRecordReachesNoAuxChannel") = []
{
    {
        auto standIn = ScopedStandIn<MultiOutPlugin>(Module::gainStandIn);
        describeTestModule();

        auto host = AdapterHost<MultiOutPlugin>("Gain");
        host.addAuxChannels(6);
        host.render(blockSize);
    }

    auto host = AdapterHost<GainPlugin>("Gain");
    host.fillInputs(0.5f);
    host.render(blockSize);
    check(host.plugin().processed > 0);
    check(host.wrapper().busLayout().outputs.size() == 1);
};
} // namespace
} // namespace AAXTests
