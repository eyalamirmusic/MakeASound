#include "VST3Common.h"
#include "Adapter.h"
#include "Conversion.h"
#include "HostParameters.h"
#include "PlugViewFactory.h"
#include "Stream.h"
#include "Text.h"
#include "../Compat/JuceState.h"
#include "../Host/BindHostBuses.h"
#include "../../Common/Math.h"
#include "../Realtime/MessageThread.h"

#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivsthostapplication.h"

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <string_view>

namespace MakeASound::VST3
{

namespace
{
// What a JUCE VST3 writes, as positively as it can be told: a VST2 bank, the
// private-data trailer its wrapper always appends, or a copyXmlToBinary blob
// from one old enough to have had no trailer. A MakeASound document is JSON, and
// a plugin's own non-JSON document carries none of these. The trailer and bank
// checks ignore the leading byte: a JUCE plugin's own state may be JSON too, yet
// its wrapper still appends the trailer, which no MakeASound document ends in.
// Only the XML blob is ruled out by a leading '{', since it starts with "VC2!".
bool isJuceState(std::string_view bytes)
{
    if (Compat::stripJucePrivateData(bytes).pluginState.size() != bytes.size()
        || Compat::readVst2Bank(bytes).has_value())
        return true;

    auto content = eacp::Strings::trimmedView(bytes, " \t\r\n");

    if (content.empty() || content.front() == '{')
        return false;

    return Compat::isJuceXmlBlob(bytes);
}
} // namespace

Adapter::Adapter(OwningPointer<Plugin> plugin,
                 ParameterIdentity identity,
                 bool midiControllers,
                 Category categoryToUse)
    : pluginWrapper(std::move(plugin), PluginFormat::VST3, identity)
    , moves(pluginWrapper, [this](int index) { return isRegistered(index); })
    , controllers(identity.vst3Controllers)
    , numShadowBuses(
          midiControllers
              ? std::min(pluginWrapper.busLayout().midiInputs.size(),
                         controllers.layout == Vst3ControllerLayout::JuceContiguous
                             ? 1
                             : maxShadowBuses)
              : 0)
    , category(categoryToUse)
{
    this->plugin().setHostEditListener(this);

    processContextRequirements.needTransportState()
        .needTempo()
        .needTimeSignature()
        .needProjectTimeMusic()
        .needBarPositionMusic()
        .needCycleMusic();

#ifndef NDEBUG
    // The parameter wins and the shadow is not registered. A JUCE port's ids are
    // a JUCE build's, which it cannot move without losing automation, so there
    // the collision is only reported.
    for (const auto& entry: this->plugin().parameters())
    {
        if (!decodeShadowId(controllers, entry.hostId, numShadowBuses))
            continue;

        eacp::Console::printError(
            eacp::Strings::concat("MakeASound: parameter \"",
                                  entry.id,
                                  "\" has host id ",
                                  entry.hostId,
                                  ", which a MIDI controller's shadow parameter "
                                  "uses; give one an explicit hostId"));
        assert(this->plugin().parameters().identity().paramIds
                   == ParamIdRule::JuceKeyHash
               && "a parameter's host id collides with a shadow parameter");
    }
#endif
}

bool Adapter::isRegistered(int index) const noexcept
{
    return pluginWrapper.plugin().parameters().isRegistered(index);
}

Adapter::~Adapter()
{
    plugin().setHostEditListener(nullptr);
}

Plugin& Adapter::plugin() noexcept
{
    return pluginWrapper.plugin();
}

PluginWrapper& Adapter::wrapper() noexcept
{
    return pluginWrapper;
}

tresult PLUGIN_API Adapter::initialize(FUnknown* context)
{
    auto result = SingleComponentEffect::initialize(context);

    if (result != Steinberg::kResultOk)
        return result;

    adoptHostMessageThread();

    // Before the host negotiates a layout, which a plugin may do by host.
    if (auto host = Steinberg::FUnknownPtr<Vst::IHostApplication>(context))
    {
        // An array type: `auto` would decay it to a pointer into a temporary.
        Vst::String128 name {};

        if (host->getName(name) == Steinberg::kResultOk)
            pluginWrapper.setHostName(toUtf8(name));
    }

    addBuses();
    registerParameters();
    registerShadowParameters();

    return Steinberg::kResultOk;
}

void Adapter::addBuses()
{
    const auto& layout = pluginWrapper.busLayout();
    Vst::String128 name {};

    auto busType = [](const Bus& bus)
    { return bus.isMain ? Vst::kMain : Vst::kAux; };
    // A host may not let the user activate an instrument's aux outputs.
    auto outputType = [&](const Bus& bus)
    { return category == Category::Instrument ? Vst::kMain : busType(bus); };
    auto busFlags = [](const auto& bus)
    { return bus.activeByDefault ? Vst::BusInfo::kDefaultActive : 0; };

    for (const auto& bus: layout.inputs)
    {
        copyTo(name, bus.name);
        addAudioInput(
            name, arrangementFor(bus.numChannels), busType(bus), busFlags(bus));
    }

    for (const auto& bus: layout.outputs)
    {
        copyTo(name, bus.name);
        addAudioOutput(
            name, arrangementFor(bus.numChannels), outputType(bus), busFlags(bus));
    }

    for (const auto& bus: layout.midiInputs)
    {
        copyTo(name, bus.name);
        addEventInput(name, 16, Vst::kMain, busFlags(bus));
    }

    for (const auto& bus: layout.midiOutputs)
    {
        copyTo(name, bus.name);
        addEventOutput(name, 16, Vst::kMain, busFlags(bus));
    }
}

void Adapter::registerParameters()
{
    const auto& list = plugin().parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (isRegistered(i))
            parameters.addParameter(new ProxyParameter(
                list.entry(i), list.identity(), unitIdFor(list, list.entry(i))));

    // The factory presets, as JUCE's wrapper publishes them: a program list on
    // the root unit, whose program-change parameter is the list's id, 'prst',
    // registered after the plugin's own, and only from two programs up. Not when
    // a parameter of the plugin already carries that id.
    publishesPrograms =
        plugin().numPrograms() > 1 && list.indexOfHostId(juceVst3ProgramId) < 0;
    Vst::String128 name {};

    if (publishesPrograms)
    {
        copyTo(name, "Factory Presets");
        auto* programs =
            new Vst::ProgramList(name,
                                 static_cast<Vst::ProgramListID>(juceVst3ProgramId),
                                 Vst::kRootUnitId);

        for (auto i = 0; i < plugin().numPrograms(); ++i)
        {
            copyTo(name, plugin().programName(i));
            programs->addProgram(name);
        }

        addProgramList(programs);
        auto* program = programs->getParameter();
        program->setNormalized(programValue());
        parameters.addParameter(program);
    }

    // IUnitInfo, which EditControllerEx1 answers from these. The root unit
    // carries the program list; with programs and no groups it is the only one.
    auto unitList = unitsFor(list);

    if (publishesPrograms && unitList.empty())
        unitList.add({Vst::kRootUnitId, Vst::kNoParentUnitId, "Root Unit"});

    for (const auto& unit: unitList)
    {
        auto programList = publishesPrograms && unit.id == Vst::kRootUnitId
                               ? static_cast<Vst::ProgramListID>(juceVst3ProgramId)
                               : Vst::kNoProgramListId;
        copyTo(name, unit.name);
        addUnit(new Vst::Unit(name, unit.id, unit.parent, programList));
    }
}

Vst::ParamValue Adapter::programValue()
{
    auto count = plugin().numPrograms();
    auto current = plugin().currentProgram();

    if (count < 2 || current < 0)
        return 0.0;

    return static_cast<double>(std::min(current, count - 1)) / (count - 1);
}

bool Adapter::selectProgram(Vst::ParamValue normalized)
{
    auto count = std::max(1, plugin().numPrograms());
    auto index =
        static_cast<int>(std::lround(Math::clampUnit(normalized) * (count - 1)));

    if (!pluginWrapper.selectProgram(index))
        return false;

    SingleComponentEffect::setParamNormalized(juceVst3ProgramId, programValue());
    return true;
}

void Adapter::registerShadowParameters()
{
    // JUCE's are registered with no flag and a default of 0, pitch bend too.
    auto juce = controllers.layout == Vst3ControllerLayout::JuceContiguous;
    auto flags =
        juce ? 0 : Vst::ParameterInfo::kCanAutomate | Vst::ParameterInfo::kIsHidden;
    auto perChannel = shadowControllersFor(controllers);

    const auto& list = plugin().parameters();
    Vst::String128 title {};

    for (auto bus = 0; bus < numShadowBuses; ++bus)
    {
        for (auto channel = 0; channel < 16; ++channel)
        {
            for (auto controller = 0; controller < perChannel; ++controller)
            {
                auto id = shadowIdFor(controllers, bus, channel, controller);

                if (list.indexOfHostId(id) >= 0)
                    continue;

                auto target = ShadowTarget {bus, channel, controller};
                auto defaultValue =
                    !juce && controller == Vst::kPitchBend ? 0.5 : 0.0;

                copyTo(title, shadowName(controllers, target, numShadowBuses));
                parameters.addParameter(
                    new Vst::Parameter(title, id, nullptr, defaultValue, 0, flags));
            }
        }
    }
}

tresult PLUGIN_API Adapter::terminate()
{
    return SingleComponentEffect::terminate();
}

tresult PLUGIN_API Adapter::setActive(TBool state)
{
    if (state)
    {
        // setupProcessing() comes only while inactive (as a new rate or block
        // size does), so a host switching to or from offline activates again
        // and the plugin is prepared with the new mode here.
        pluginWrapper.prepare(processSetup.sampleRate,
                              processSetup.maxSamplesPerBlock,
                              processSetup.processMode == Vst::kOffline);
        pluginWrapper.reset();
        prepared = true;
        active = true;
    }
    else
    {
        active = false;
    }

    return SingleComponentEffect::setActive(state);
}

tresult PLUGIN_API Adapter::setState(IBStream* state)
{
    if (state == nullptr)
        return Steinberg::kInvalidArgument;

    try
    {
        auto document = readAll(*state);
        auto context = stateContextOf(state);

        // A session a JUCE build of the plugin saved goes to the plugin's
        // loadForeignState; off the message thread the wrapper queues it and
        // raises parameterValuesChanged once it ran, which repeats what follows.
        if (isJuceState(document))
            pluginWrapper.loadForeignState(Compat::juceVST3State(document, context));
        else
            pluginWrapper.loadState(document, context);

        // The host re-reads every value, so the next block sends none of them.
        moves.takeAllAsBaseline();
        notifyHostParamValuesChanged();
        notifyHostIfLatencyChanged();
    }
    catch (...)
    {
    }

    return Steinberg::kResultOk;
}

tresult PLUGIN_API Adapter::getState(IBStream* state)
{
    if (state == nullptr)
        return Steinberg::kInvalidArgument;

    try
    {
        auto document = pluginWrapper.saveState(stateContextOf(state));

        if (document.empty())
            return Steinberg::kResultOk;

        return writeAll(*state, document) ? Steinberg::kResultOk
                                          : Steinberg::kResultFalse;
    }
    catch (...)
    {
        return Steinberg::kResultFalse;
    }
}

tresult PLUGIN_API Adapter::setBusArrangements(Vst::SpeakerArrangement* inputs,
                                               int32 numIns,
                                               Vst::SpeakerArrangement* outputs,
                                               int32 numOuts)
{
    const auto& layout = pluginWrapper.busLayout();

    if (active || numIns != layout.inputs.size() || numOuts != layout.outputs.size())
        return Steinberg::kResultFalse;

    auto proposed = layout;

    for (auto i = 0; i < numIns; ++i)
        proposed.inputs[i].numChannels = Vst::SpeakerArr::getChannelCount(inputs[i]);

    for (auto i = 0; i < numOuts; ++i)
        proposed.outputs[i].numChannels =
            Vst::SpeakerArr::getChannelCount(outputs[i]);

    if (!pluginWrapper.setLayout(proposed))
        return Steinberg::kResultFalse;

    return SingleComponentEffect::setBusArrangements(
        inputs, numIns, outputs, numOuts);
}

tresult PLUGIN_API Adapter::canProcessSampleSize(int32 symbolicSampleSize)
{
    return symbolicSampleSize == Vst::kSample32 ? Steinberg::kResultTrue
                                                : Steinberg::kResultFalse;
}

tresult PLUGIN_API Adapter::setProcessing(TBool state)
{
    if (state)
        pluginWrapper.reset();

    return Steinberg::kResultOk;
}

uint32 PLUGIN_API Adapter::getLatencySamples()
{
    return static_cast<uint32>(latency.read(plugin()));
}

uint32 PLUGIN_API Adapter::getTailSamples()
{
    return tailAs<uint32>(plugin(), Vst::kInfiniteTail);
}

void Adapter::notifyHostIfLatencyChanged()
{
    if (!eacp::Threads::isMainThread())
    {
        eacp::Threads::callAsync([self = Steinberg::IPtr<Adapter>(this)]
                                 { self->notifyHostIfLatencyChanged(); });
        return;
    }

    pluginWrapper.takeLatencyChanged();

    if (componentHandler && latency.takeChange(plugin()))
        componentHandler->restartComponent(Vst::kLatencyChanged);
}

void Adapter::notifyHostParamValuesChanged()
{
    if (!eacp::Threads::isMainThread())
    {
        eacp::Threads::callAsync([self = Steinberg::IPtr<Adapter>(this)]
                                 { self->notifyHostParamValuesChanged(); });
        return;
    }

    if (componentHandler)
        componentHandler->restartComponent(Vst::kParamValuesChanged);
}

void Adapter::markHostDirty()
{
    if (!eacp::Threads::isMainThread())
    {
        eacp::Threads::callAsync([self = Steinberg::IPtr<Adapter>(this)]
                                 { self->markHostDirty(); });
        return;
    }

    if (!componentHandler)
        return;

    if (auto handler =
            Steinberg::FUnknownPtr<Vst::IComponentHandler2>(componentHandler))
        handler->setDirty(true);
}

tresult PLUGIN_API Adapter::process(Vst::ProcessData& data) noexcept
{
    if (data.symbolicSampleSize != Vst::kSample32)
        return Steinberg::kResultFalse;

    if (!prepared)
    {
        for (auto bus = 0; bus < data.numOutputs; ++bus)
        {
            auto& output = data.outputs[bus];
            clearChannels(
                output.channelBuffers32, output.numChannels, data.numSamples);
        }

        return Steinberg::kResultOk;
    }

    pluginWrapper.clearMidi();
    applyParameterChanges(data.inputParameterChanges, data.numSamples);

    pluginWrapper.setPlayhead(data.processContext != nullptr
                                  ? toPlayhead(*data.processContext)
                                  : Playhead {});
    // The block's own mode: the spec has it match setupProcessing()'s, but some
    // hosts set it only here. A block that disagrees keeps the prepared spec, as
    // re-preparing is for setActive() and never on the audio thread.
    pluginWrapper.setOffline(data.processMode == Vst::kOffline);

    if (data.inputEvents != nullptr)
        collectEvents(*data.inputEvents);

    pluginWrapper.sortMidiInByOffset();

    if (data.numSamples > 0)
    {
        bindHostBuses(
            pluginWrapper,
            data.inputs,
            data.numInputs,
            data.outputs,
            data.numOutputs,
            data.numSamples,
            [](const Vst::AudioBusBuffers& bus)
            { return std::max(0, static_cast<int>(bus.numChannels)); },
            [](const Vst::AudioBusBuffers& bus) { return bus.channelBuffers32; });
        pluginWrapper.process();

        for (auto bus = 0; bus < data.numOutputs; ++bus)
            data.outputs[bus].silenceFlags = 0;

        if (data.outputEvents != nullptr)
            emitEvents(*data.outputEvents);
    }

    // A zero-sample flush carries them too, so a stopped host still hears them.
    if (data.outputParameterChanges != nullptr)
        emitParameterChanges(*data.outputParameterChanges);

    return Steinberg::kResultOk;
}

// One point at offset 0 per plugin move.
void Adapter::emitParameterChanges(Vst::IParameterChanges& changes) noexcept
{
    const auto& list = plugin().parameters();

    moves.emitMoves(
        [&](int index, float value)
        {
            auto queueIndex = int32 {};
            auto pointIndex = int32 {};

            if (auto* queue =
                    changes.addParameterData(list.entry(index).hostId, queueIndex))
                queue->addPoint(0, value, pointIndex);
        });
}

void Adapter::applyParameterChanges(Vst::IParameterChanges* changes,
                                    int numSamples) noexcept
{
    const auto& list = plugin().parameters();
    auto numQueues = changes != nullptr ? changes->getParameterCount() : 0;

    for (auto q = 0; q < numQueues; ++q)
    {
        auto* queue = changes->getParameterData(q);

        if (queue == nullptr)
            continue;

        auto id = queue->getParameterId();

        if (auto index = list.indexOfHostId(id); index >= 0)
        {
            pushPoints(index, *queue, numSamples);
            continue;
        }

        auto target = decodeShadowId(controllers, id, numShadowBuses);

        if (!target)
            continue;

        auto offset = int32 {};
        auto value = Vst::ParamValue {};

        for (auto p = 0; p < queue->getPointCount(); ++p)
            if (queue->getPoint(p, offset, value) == Steinberg::kResultOk)
                pluginWrapper.pushMidiIn(
                    target->bus,
                    shadowEvent(*target, offset, static_cast<float>(value)));
    }

    pluginWrapper.applyParameterChanges(numSamples);

    // Not echoed back: neither a ramp carried from the last block nor a queue,
    // whose held parameter dropped it for the gesture to report.
    moves.takeAppliedAsBaseline();

    for (auto q = 0; q < numQueues; ++q)
    {
        auto* queue = changes->getParameterData(q);

        if (queue == nullptr || queue->getPointCount() <= 0)
            continue;

        if (auto index = list.indexOfHostId(queue->getParameterId()); index >= 0)
            moves.takeAsBaseline(index);
    }
}

// Each point ends a line from the one before, the first from the value at
// sample -1 (ivstparameterchanges.h); a segment of one sample or less is a
// jump. Clamped into the block, so the last point is the block's end value.
void Adapter::pushPoints(int index,
                         Vst::IParamValueQueue& queue,
                         int numSamples) noexcept
{
    const auto& param = plugin().parameters()[index];
    auto stepped = param.isDiscrete() || param.numSteps() > 0;
    auto lastSample = std::max(0, numSamples - 1);
    auto start = -1;

    for (auto p = 0; p < queue.getPointCount(); ++p)
    {
        auto point = int32 {};
        auto value = Vst::ParamValue {};

        if (queue.getPoint(p, point, value) != Steinberg::kResultOk)
            continue;

        auto offset = std::clamp(static_cast<int>(point), 0, lastSample);
        auto length = offset - start;
        auto normalized = static_cast<float>(value);

        if (stepped || length <= 1)
            pluginWrapper.pushParameterChange(index, offset, normalized);
        else
            pluginWrapper.pushParameterChange(index, start, normalized, length);

        start = offset;
    }
}

void Adapter::collectEvents(Vst::IEventList& events) noexcept
{
    auto numBuses = pluginWrapper.busLayout().midiInputs.size();
    auto numEvents = events.getEventCount();

    for (auto i = 0; i < numEvents; ++i)
    {
        auto in = Vst::Event {};
        auto out = MIDI::Event {};

        if (events.getEvent(i, in) != Steinberg::kResultOk || !fromVst3(in, out))
            continue;

        // Live sends INT_MIN.
        auto bus = in.busIndex >= 0 && in.busIndex < numBuses ? in.busIndex : 0;
        pluginWrapper.pushMidiIn(bus, out);
    }
}

void Adapter::emitEvents(Vst::IEventList& events) noexcept
{
    const auto& buses = pluginWrapper.midiOut();

    for (auto bus = 0; bus < buses.size(); ++bus)
    {
        for (const auto& event: buses[bus])
        {
            auto out = Vst::Event {};

            if (toVst3(event, bus, out))
                events.addEvent(out);
        }
    }
}

tresult PLUGIN_API Adapter::setComponentState(IBStream*)
{
    return Steinberg::kResultOk;
}

Vst::ParamValue PLUGIN_API Adapter::getParamNormalized(Vst::ParamID id)
{
    if (auto index = plugin().parameters().indexOfHostId(id); index >= 0)
        return pluginWrapper.getNormalizedParameter(index);

    if (publishesPrograms && id == juceVst3ProgramId)
        return programValue();

    return SingleComponentEffect::getParamNormalized(id);
}

tresult PLUGIN_API Adapter::setParamNormalized(Vst::ParamID id,
                                               Vst::ParamValue value)
{
    if (auto index = plugin().parameters().indexOfHostId(id); index >= 0)
    {
        pluginWrapper.setNormalizedParameter(index, static_cast<float>(value));
        moves.takeAsBaseline(index);
        notifyHostIfLatencyChanged();
        return Steinberg::kResultTrue;
    }

    // The host picked a factory preset, on the UI thread. The same value in
    // the processor's parameter changes is let go: the controller already took
    // it, and a program change allocates.
    if (publishesPrograms && id == juceVst3ProgramId)
        return selectProgram(value) ? Steinberg::kResultTrue
                                    : Steinberg::kResultFalse;

    return SingleComponentEffect::setParamNormalized(id, value);
}

Steinberg::IPlugView* PLUGIN_API Adapter::createView(FIDString name)
{
    if (name == nullptr || std::string_view(name) != Vst::ViewType::kEditor)
        return nullptr;

    // No editor at all: no view, and the host shows its own parameter page.
    if (!plugin().hasEditor())
        return nullptr;

    return createPlugView(*static_cast<Vst::IAudioProcessor*>(this), plugin());
}

tresult PLUGIN_API Adapter::getMidiControllerAssignment(int32 busIndex,
                                                        Steinberg::int16 channel,
                                                        Vst::CtrlNumber controller,
                                                        Vst::ParamID& id)
{
    // JUCE's layout answers for any bus, as JUCE does, with bus 0's ids.
    auto juce = controllers.layout == Vst3ControllerLayout::JuceContiguous;

    if (busIndex < 0 || (!juce && busIndex >= numShadowBuses) || numShadowBuses == 0
        || channel < 0 || channel > 15 || controller < 0
        || controller >= shadowControllersFor(controllers))
        return Steinberg::kResultFalse;

    auto shadow = shadowIdFor(controllers, juce ? 0 : busIndex, channel, controller);

    if (plugin().parameters().indexOfHostId(shadow) >= 0)
        return Steinberg::kResultFalse;

    id = shadow;
    return Steinberg::kResultTrue;
}

tresult PLUGIN_API Adapter::setChannelContextInfos(Vst::IAttributeList* list)
{
    if (list == nullptr)
        return Steinberg::kInvalidArgument;

    try
    {
        pluginWrapper.setTrackInfo(toTrackInfo(*list));
    }
    catch (...)
    {
        return Steinberg::kResultFalse;
    }

    return Steinberg::kResultOk;
}

void Adapter::beginParameterEdit(int index) noexcept
{
    pluginWrapper.holdParameter(index);

    if (isRegistered(index))
        beginEdit(plugin().parameters().entry(index).hostId);
}

void Adapter::performParameterEdit(int index, float normalized) noexcept
{
    if (isRegistered(index))
    {
        performEdit(plugin().parameters().entry(index).hostId, normalized);
        moves.takeAsBaseline(index);
    }

    notifyHostIfLatencyChanged();
}

void Adapter::endParameterEdit(int index) noexcept
{
    if (isRegistered(index))
        endEdit(plugin().parameters().entry(index).hostId);

    pluginWrapper.releaseParameter(index);
}

void Adapter::beginParameterEditGroup() noexcept
{
    startGroupEdit();
}

void Adapter::endParameterEditGroup() noexcept
{
    finishGroupEdit();
}

void Adapter::latencyChanged() noexcept
{
    notifyHostIfLatencyChanged();
}

void Adapter::parameterInfoChanged() noexcept
{
    const auto& list = plugin().parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (isRegistered(i))
            if (auto* proxy = parameters.getParameter(list.entry(i).hostId))
                static_cast<ProxyParameter*>(proxy)->refreshInfo();

    if (componentHandler)
        componentHandler->restartComponent(Vst::kParamTitlesChanged);
}

void Adapter::parameterValuesChanged() noexcept
{
    moves.takeAllAsBaseline();
    notifyHostParamValuesChanged();
    notifyHostIfLatencyChanged();
}

void Adapter::stateChanged() noexcept
{
    markHostDirty();
}

tresult PLUGIN_API Adapter::queryInterface(const Steinberg::TUID _iid, void** obj)
{
    DEF_INTERFACE(Vst::IMidiMapping)
    DEF_INTERFACE(Vst::ChannelContext::IInfoListener)
    return SingleComponentEffect::queryInterface(_iid, obj);
}

} // namespace MakeASound::VST3
