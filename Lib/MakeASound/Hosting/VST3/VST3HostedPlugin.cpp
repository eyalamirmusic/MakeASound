#include "../../Plugin/VST3/VST3Common.h"
#include "VST3HostedPlugin.h"
#include "../JuceHostCompat.h"
#include "../../Plugin/Realtime/MessageThread.h"
#include "VST3Strings.h"

#include <base/source/fobject.h>
#include <public.sdk/source/common/memorystream.h>
#include <pluginterfaces/vst/ivstunits.h>
#include <pluginterfaces/vst/vstspeaker.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace MakeASound::Hosting
{

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace
{
// Room in the parameter-change queues past the plugin's own count: a plugin may
// report ids it never listed (its MIDI-mapped controllers), and a queue that
// grows in process() allocates.
constexpr int changeQueueHeadroom = 256;

// One bit per channel: every bit set says the whole bus is silent.
constexpr auto allChannelsSilent = ~uint64 {0};

SpeakerArrangement arrangementFor(int numChannels) noexcept
{
    using namespace SpeakerArr;

    switch (numChannels)
    {
        case 0:
            return kEmpty;
        case 1:
            return kMono;
        case 2:
            return kStereo;
        case 3:
            return k30Music;
        case 4:
            return k40Music;
        case 5:
            return k50;
        case 6:
            return k51;
        case 7:
            return k61Music;
        case 8:
            return k71Music;
        default:
            break;
    }

    // Past the named ones, the first speakers of that count, so a wider bus is
    // asked for as itself rather than as an empty one.
    if (numChannels > 8 && numChannels < 64)
        return (SpeakerArrangement {1} << numChannels) - 1;

    return numChannels == 64 ? ~SpeakerArrangement {0} : kEmpty;
}

// The SDK's, not MakeASound's of the same name.
using VstContext = Steinberg::Vst::ProcessContext;

float unitValue(float value) noexcept
{
    return std::clamp(value, 0.f, 1.f);
}

float from7Bit(int value) noexcept
{
    return static_cast<float>(std::clamp(value, 0, 127)) / 127.f;
}

// A controller, channel pressure, bend or program change the plugin sent out:
// VST3 carries those as LegacyMIDICCOutEvent, in 7-bit values.
void addLegacyController(const LegacyMIDICCOutEvent& cc,
                         int offset,
                         MIDI::Buffer& target) noexcept
{
    auto channel = static_cast<int>(cc.channel);

    if (cc.controlNumber < 128)
    {
        target.add(MIDI::Event::controlChange(
            channel, cc.controlNumber, from7Bit(cc.value), offset));
        return;
    }

    switch (cc.controlNumber)
    {
        case kAfterTouch:
            target.add(
                MIDI::Event::channelAftertouch(channel, from7Bit(cc.value), offset));
            break;

        case kPitchBend:
        {
            constexpr auto centre = 8192.f;
            auto raw = (cc.value & 0x7f) | ((cc.value2 & 0x7f) << 7);
            target.add(MIDI::Event::pitchBend(
                channel, (static_cast<float>(raw) - centre) / centre, offset));
            break;
        }

        case kCtrlProgramChange:
            target.add(MIDI::Event::programChange(
                channel, std::clamp(static_cast<int>(cc.value), 0, 127), offset));
            break;

        default:
            break;
    }
}

int numSamplesOf(const ProcessContext& context) noexcept
{
    if (!context.outputs.empty())
        return context.outputs[0].getNumSamples();

    if (!context.inputs.empty())
        return context.inputs[0].getNumSamples();

    return 0;
}
} // namespace

// The host side of every edit the plugin makes in its own GUI. In VST3 the HOST
// tells the processor (inputParameterChanges), so without this a knob turned in
// the plugin's window changes the controller and nothing else.
struct VST3HostedPlugin::ComponentHandler
    : public FObject
    , public IComponentHandler
{
    explicit ComponentHandler(VST3HostedPlugin& ownerToUse)
        : owner(&ownerToUse)
    {
    }

    tresult PLUGIN_API beginEdit(ParamID id) override
    {
        if (owner == nullptr)
            return kResultFalse;

        owner->beginEdit(id);
        return kResultOk;
    }

    tresult PLUGIN_API performEdit(ParamID id, ParamValue normalized) override
    {
        if (owner == nullptr)
            return kResultFalse;

        owner->performEdit(id, normalized);
        return kResultOk;
    }

    tresult PLUGIN_API endEdit(ParamID id) override
    {
        if (owner == nullptr)
            return kResultFalse;

        owner->endEdit(id);
        return kResultOk;
    }

    tresult PLUGIN_API restartComponent(int32 flags) override
    {
        if (owner == nullptr)
            return kResultFalse;

        owner->restart(flags);
        return kResultOk;
    }

    // The plugin holds a reference, and may release it after the owner is gone.
    void detach() noexcept { owner = nullptr; }

    // clang-format off
    OBJ_METHODS(ComponentHandler, FObject)
    REFCOUNT_METHODS(FObject)
    DEFINE_INTERFACES
        DEF_INTERFACE(IComponentHandler)
    END_DEFINE_INTERFACES(FObject)
    // clang-format on

    VST3HostedPlugin* owner = nullptr;
};

VST3HostedPlugin::VST3HostedPlugin(
    PluginDescription description,
    std::shared_ptr<::VST3::Hosting::Module> moduleToUse,
    IPtr<IHostApplication> hostToUse,
    IPtr<VST3RunLoop> runLoopToUse,
    IPtr<IComponent> componentToUse,
    IPtr<IEditController> controllerToUse,
    bool separateControllerToUse)
    : HostedPlugin(std::move(description))
    , module(std::move(moduleToUse))
    , hostApplication(std::move(hostToUse))
    , runLoop(std::move(runLoopToUse))
    , component(std::move(componentToUse))
    , controller(std::move(controllerToUse))
    , separateController(separateControllerToUse)
    , self(std::make_shared<VST3HostedPlugin*>(this))
{
    processor = FUnknownPtr<IAudioProcessor>(component);

    if (controller)
        midiMapping = FUnknownPtr<IMidiMapping>(controller);

    readBusLayout();
    buildParameters();
    readPrograms();

    // Installed last: the plugin may call straight back into performEdit or
    // restartComponent from here, and everything those reach must exist.
    if (controller)
    {
        handler = owned(new ComponentHandler(*this));
        controller->setComponentHandler(handler);
    }
}

VST3HostedPlugin::~VST3HostedPlugin()
{
    // A flush still posted to the message loop finds nothing to reach.
    self.reset();

    stopProcessing();

    // Before terminate(), and before anything the handler reaches is destroyed.
    if (controller)
        controller->setComponentHandler(nullptr);

    if (handler)
        handler->detach();

    if (separateController)
    {
        auto componentPoint = FUnknownPtr<IConnectionPoint>(component);
        auto controllerPoint = FUnknownPtr<IConnectionPoint>(controller);

        if (componentPoint && controllerPoint)
        {
            componentPoint->disconnect(controllerPoint);
            controllerPoint->disconnect(componentPoint);
        }

        controller->terminate();
    }

    controller = nullptr;
    midiMapping = nullptr;
    processor = nullptr;

    if (component)
        component->terminate();

    // Nothing may call into the module once it is unloaded, whatever the plugin
    // left registered.
    if (runLoop)
        runLoop->clear();
}

void VST3HostedPlugin::readBusLayout()
{
    layout = BusLayout();

    auto collectAudio = [this](BusDirection direction, Vector<Bus>& target)
    {
        for (auto i = int32 {0}; i < component->getBusCount(kAudio, direction); ++i)
        {
            auto info = BusInfo();

            if (component->getBusInfo(kAudio, direction, i, info) != kResultOk)
                continue;

            auto bus = Bus();
            bus.name = VST3Strings::toUtf8(info.name);
            bus.numChannels = info.channelCount;
            bus.isMain = info.busType == kMain;
            bus.activeByDefault = (info.flags & BusInfo::kDefaultActive) != 0;
            target.add(bus);
        }
    };

    auto collectMidi = [this](BusDirection direction, Vector<MidiBus>& target)
    {
        for (auto i = int32 {0}; i < component->getBusCount(kEvent, direction); ++i)
        {
            auto info = BusInfo();

            if (component->getBusInfo(kEvent, direction, i, info) != kResultOk)
                continue;

            auto bus = MidiBus();
            bus.name = VST3Strings::toUtf8(info.name);
            bus.activeByDefault = (info.flags & BusInfo::kDefaultActive) != 0;
            target.add(bus);
        }
    };

    collectAudio(kInput, layout.inputs);
    collectAudio(kOutput, layout.outputs);
    collectMidi(kInput, layout.midiInputs);
    collectMidi(kOutput, layout.midiOutputs);
}

namespace
{
// Each unit's parent, as JUCE's host reads them (initialiseParameterList): the
// IUnitInfo of the component, else of the controller, from unit index 1, the
// root (index 0) being its own.
std::map<UnitID, UnitID> unitParents(IComponent* component,
                                     IEditController* controller)
{
    auto parents = std::map<UnitID, UnitID>();
    auto units = FUnknownPtr<IUnitInfo>(component);

    if (!units)
        units = FUnknownPtr<IUnitInfo>(controller);

    if (!units)
        return parents;

    for (auto i = int32 {1}; i < units->getUnitCount(); ++i)
    {
        auto unit = UnitInfo();
        units->getUnitInfo(i, unit);
        parents[unit.id] = unit.parentUnitId;
    }

    return parents;
}

// A unit's group path, outermost first. An unknown unit (or parent) is the
// root, as JUCE files it.
Vector<int64_t> unitPath(UnitID unit, const std::map<UnitID, UnitID>& parents)
{
    constexpr auto maxDepth = 64;
    auto path = Vector<int64_t>();

    while (unit != kRootUnitId && path.size() < maxDepth)
    {
        auto found = parents.find(unit);

        if (found == parents.end())
            break;

        path.insert(0, static_cast<int64_t>(unit));
        unit = found->second;
    }

    return path;
}
} // namespace

void VST3HostedPlugin::buildParameters()
{
    // Per controller parameter: its storage index or -1, and its unit path.
    auto listed = Vector<int>();
    auto paths = Vector<Vector<int64_t>>();

    if (controller)
    {
        auto parents = unitParents(component, controller);

        for (auto i = int32 {0}; i < controller->getParameterCount(); ++i)
        {
            auto info = ParameterInfo();
            auto valid = controller->getParameterInfo(i, info) == kResultOk;

            paths.add(valid ? unitPath(info.unitId, parents) : Vector<int64_t>());

            // A hidden parameter is the plugin's own plumbing, most often the
            // thousands its IMidiMapping maps controllers onto: never shown, and
            // reached through MIDI rather than by index.
            if (valid && (info.flags & ParameterInfo::kIsHidden) == 0)
            {
                listed.add(storage.size());
                storage.add(EA::makeOwned<VST3HostedParameter>(
                    *controller, info, static_cast<VST3ParameterSink&>(*this)));
            }
            else
            {
                listed.add(-1);
            }
        }
    }

    // JUCE counted every parameter, in its unit tree's order.
    for (auto position: Compat::juceParameterTreeOrder(paths))
        controllerIndices.add(listed[position]);

    group.addAll(storage);

    for (auto& param: storage)
        byId.add(param.get());

    std::sort(byId.begin(),
              byId.end(),
              [](const VST3HostedParameter* a, const VST3HostedParameter* b)
              { return a->paramId() < b->paramId(); });

    setParameters(ParameterList {group, hostedPluginIdentity()});
}

namespace
{
// The program list `unit` carries, else the root unit's, else none.
ProgramListID programListOf(IUnitInfo& units, UnitID unit)
{
    auto own = kNoProgramListId;
    auto root = kNoProgramListId;

    for (auto i = int32 {0}; i < units.getUnitCount(); ++i)
    {
        auto info = UnitInfo();

        if (units.getUnitInfo(i, info) != kResultOk)
            continue;

        if (info.id == unit)
            own = info.programListId;

        if (info.id == kRootUnitId)
            root = info.programListId;
    }

    return own != kNoProgramListId ? own : root;
}

// The names in program list `list`; empty when no list has that id.
Vector<std::string> programNamesOf(IUnitInfo& units, ProgramListID list)
{
    auto names = Vector<std::string>();

    for (auto i = int32 {0}; i < units.getProgramListCount(); ++i)
    {
        auto info = ProgramListInfo();

        if (units.getProgramListInfo(i, info) != kResultOk || info.id != list)
            continue;

        for (auto program = int32 {0}; program < info.programCount; ++program)
        {
            // An array type: `auto` would decay it to a pointer.
            String128 name {};
            auto found = units.getProgramName(list, program, name) == kResultOk;
            names.add(found ? VST3Strings::toUtf8(name) : std::string());
        }

        break;
    }

    return names;
}
} // namespace

void VST3HostedPlugin::readPrograms()
{
    if (!controller)
        return;

    auto program = ParameterInfo();
    auto found = false;

    for (auto i = int32 {0}; i < controller->getParameterCount() && !found; ++i)
        found = controller->getParameterInfo(i, program) == kResultOk
                && (program.flags & ParameterInfo::kIsProgramChange) != 0;

    if (!found)
        return;

    programParamId = program.id;

    auto units = FUnknownPtr<IUnitInfo>(component);

    if (!units)
        units = FUnknownPtr<IUnitInfo>(controller);

    if (units)
        if (auto list = programListOf(*units, program.unitId);
            list != kNoProgramListId)
            programNames = programNamesOf(*units, list);

    // No list: the parameter's own text for each of its steps.
    if (programNames.empty() && program.stepCount > 0)
    {
        for (auto step = int32 {0}; step <= program.stepCount; ++step)
        {
            String128 text {};
            auto normalized = static_cast<ParamValue>(step) / program.stepCount;
            auto named =
                controller->getParamStringByValue(programParamId, normalized, text)
                == kResultOk;
            programNames.add(named ? VST3Strings::toUtf8(text) : std::string());
        }
    }
}

std::string VST3HostedPlugin::programName(int index) const
{
    return index >= 0 && index < programNames.size() ? programNames[index]
                                                     : std::string();
}

int VST3HostedPlugin::currentProgram() const
{
    const auto count = programNames.size();

    if (count == 0 || !controller)
        return -1;

    const auto value = controller->getParamNormalized(programParamId);
    const auto index = static_cast<int>(std::lround(value * (count - 1)));
    return std::clamp(index, 0, count - 1);
}

void VST3HostedPlugin::setCurrentProgram(int index)
{
    const auto count = programNames.size();

    if (index < 0 || index >= count || !controller)
        return;

    const auto normalized =
        count > 1 ? static_cast<float>(index) / static_cast<float>(count - 1) : 0.f;

    // A host edit, as any parameter's: the controller, then the processor's
    // next block. A hidden program parameter is not listed, so it goes straight.
    if (auto* param = findParameter(programParamId))
    {
        param->setValue(normalized);
    }
    else
    {
        controller->setParamNormalized(programParamId, normalized);
        pendingEdits.push({programParamId, normalized});
    }

    // The program moved the other values, whether or not the plugin said so.
    refreshValues();
    notifyHostParameterValuesChanged();
}

VST3HostedParameter* VST3HostedPlugin::findParameter(ParamID id) const noexcept
{
    auto before = [](const VST3HostedParameter* param, ParamID target)
    { return param->paramId() < target; };
    auto found = std::lower_bound(byId.begin(), byId.end(), id, before);

    if (found == byId.end() || (*found)->paramId() != id)
        return nullptr;

    return *found;
}

int VST3HostedPlugin::indexOfParamId(ParamID id) const noexcept
{
    return parameters().indexOf(findParameter(id));
}

int VST3HostedPlugin::indexForControllerIndex(int32_t controllerIndex) const noexcept
{
    if (controllerIndex < 0 || controllerIndex >= controllerIndices.size())
        return -1;

    return controllerIndices[static_cast<int>(controllerIndex)];
}

bool VST3HostedPlugin::applyArrangement(const BusLayout& proposed) const
{
    if (!processor)
        return false;

    auto side = [](const Vector<Bus>& buses)
    {
        auto arrangements = std::vector<SpeakerArrangement>();

        for (const auto& bus: buses)
            arrangements.push_back(arrangementFor(bus.numChannels));

        return arrangements;
    };

    auto inputs = side(proposed.inputs);
    auto outputs = side(proposed.outputs);

    return processor->setBusArrangements(inputs.empty() ? nullptr : inputs.data(),
                                         static_cast<int32>(inputs.size()),
                                         outputs.empty() ? nullptr : outputs.data(),
                                         static_cast<int32>(outputs.size()))
           == kResultTrue;
}

bool VST3HostedPlugin::acceptsLayout(const BusLayout& proposed) const
{
    // The plugin's buses are its own: only their channel counts can be asked
    // for, and the plugin answers.
    if (proposed.inputs.size() != layout.inputs.size()
        || proposed.outputs.size() != layout.outputs.size())
        return false;

    // The arrangement it holds needs no asking, which an active plugin may not
    // be asked anyway.
    auto sameCounts = [](const Vector<Bus>& a, const Vector<Bus>& b)
    {
        for (auto i = 0; i < a.size(); ++i)
            if (a[i].numChannels != b[i].numChannels)
                return false;

        return true;
    };

    if (sameCounts(proposed.inputs, layout.inputs)
        && sameCounts(proposed.outputs, layout.outputs))
        return true;

    auto accepted = applyArrangement(proposed);

    // Asking changes the plugin's arrangement; the one it was prepared with
    // stands until the next prepare().
    applyArrangement(layout);
    return accepted;
}

void VST3HostedPlugin::stopProcessing()
{
    prepared.store(false, std::memory_order_release);

    if (processor && processing)
        processor->setProcessing(false);

    processing = false;

    if (component && active)
        component->setActive(false);

    active = false;
}

void VST3HostedPlugin::activateBuses(bool shouldBeActive)
{
    // Only the buses this host drives: a main bus with channels always, an aux
    // bus as the layout says, which is as the plugin declared it unless a
    // prepare() switched it. Switching on an aux bus the plugin ships off (a
    // synth's sidechain) makes it one the plugin may read every block.
    auto activateAudio = [&](BusDirection direction, const Vector<Bus>& buses)
    {
        for (auto i = int32 {0}; i < component->getBusCount(kAudio, direction); ++i)
        {
            auto index = static_cast<int>(i);
            auto wanted = index < buses.size() && buses[index].numChannels > 0
                          && (buses[index].isMain || buses[index].activeByDefault);
            component->activateBus(kAudio, direction, i, shouldBeActive && wanted);
        }
    };

    auto activateEvents = [&](BusDirection direction)
    {
        for (auto i = int32 {0}; i < component->getBusCount(kEvent, direction); ++i)
        {
            auto info = BusInfo();

            if (component->getBusInfo(kEvent, direction, i, info) != kResultOk)
                continue;

            auto wanted =
                info.busType == kMain || (info.flags & BusInfo::kDefaultActive) != 0;
            component->activateBus(kEvent, direction, i, shouldBeActive && wanted);
        }
    };

    activateAudio(kInput, layout.inputs);
    activateAudio(kOutput, layout.outputs);
    activateEvents(kInput);
    activateEvents(kOutput);
}

void VST3HostedPlugin::release()
{
    if (!component)
        return;

    auto wasActive = active;
    stopProcessing();

    // Buses switch only while the component is inactive.
    if (wasActive)
        activateBuses(false);
}

void VST3HostedPlugin::reset() noexcept
{
    // The flush VST3 allows on the audio thread: setProcessing() may "reset some
    // buffers (like Delay line or Reverb)"; setActive() is the message thread's.
    if (!prepared.load(std::memory_order_acquire) || !processor || !processing)
        return;

    processor->setProcessing(false);
    processor->setProcessing(true);
}

void VST3HostedPlugin::prepare(const ProcessSpec& spec)
{
    if (!processor || !component)
        return;

    // setupProcessing() must run while the component is inactive.
    stopProcessing();

    if (spec.layout.inputs.size() == layout.inputs.size()
        && spec.layout.outputs.size() == layout.outputs.size()
        && applyArrangement(spec.layout))
    {
        // The counts, and which aux buses are on.
        auto take = [](Vector<Bus>& buses, const Vector<Bus>& wanted)
        {
            for (auto i = 0; i < buses.size(); ++i)
            {
                buses[i].numChannels = wanted[i].numChannels;

                if (!buses[i].isMain)
                    buses[i].activeByDefault = wanted[i].activeByDefault;
            }
        };

        take(layout.inputs, spec.layout.inputs);
        take(layout.outputs, spec.layout.outputs);
    }
    else
    {
        applyArrangement(layout);
    }

    sampleRate = spec.sampleRate;
    maxBlockSize = std::max(spec.maxBlockSize, 0);
    processMode = spec.isOffline ? kOffline : kRealtime;
    continuousSamples = 0;
    rewindFallbackPlayhead();

    // Everything process() touches, sized here: a block must not allocate.
    inputBuses.resize(layout.inputs.size());
    outputBuses.resize(layout.outputs.size());
    inputTables.resize(layout.inputs.size());
    outputTables.resize(layout.outputs.size());

    auto channels = [](const Bus& bus)
    { return static_cast<size_t>(std::max(0, bus.numChannels)); };

    for (auto i = 0; i < layout.inputs.size(); ++i)
        inputTables[i].assign(channels(layout.inputs[i]), nullptr);

    for (auto i = 0; i < layout.outputs.size(); ++i)
        outputTables[i].assign(channels(layout.outputs[i]), nullptr);

    silence.assign(static_cast<size_t>(maxBlockSize), 0.f);
    scratch.assign(static_cast<size_t>(maxBlockSize), 0.f);

    // The input's points: one per parameter from the audio thread, two per
    // change of a full paramChanges, the edit queue and the MIDI mapped to
    // parameters. The output's: four a parameter, which no plugin we know
    // exceeds; past them its points are refused, never allocated.
    auto maxParameters = storage.size() + changeQueueHeadroom;
    auto midiBuses = std::max(1, layout.midiInputs.size());
    inputChanges.reserve(maxParameters,
                         storage.size()
                             + 2 * ProcessContext::defaultParameterChangeCapacity
                             + editQueueCapacity
                             + midiBuses * ProcessContext::defaultMidiCapacity);
    outputChanges.reserve(maxParameters, 4 * maxParameters);
    inputEvents.setMaxSize(ProcessContext::defaultMidiCapacity);
    outputEvents.setMaxSize(ProcessContext::defaultMidiCapacity);

    auto setup = ProcessSetup();
    setup.processMode = processMode;
    setup.symbolicSampleSize = kSample32;
    setup.maxSamplesPerBlock = maxBlockSize;
    setup.sampleRate = sampleRate;
    processor->setupProcessing(setup);

    activateBuses(true);

    component->setActive(true);
    active = true;
    processor->setProcessing(true);
    processing = true;

    latency.store(static_cast<int>(processor->getLatencySamples()));
    prepared.store(true, std::memory_order_release);
}

int VST3HostedPlugin::latencySamples() const noexcept
{
    return latency.load();
}

int VST3HostedPlugin::tailSamples() const noexcept
{
    if (!processor)
        return 0;

    auto tail = processor->getTailSamples();

    if (tail == kInfiniteTail)
        return infiniteTail;

    return static_cast<int>(std::min<uint32>(tail, infiniteTail));
}

void VST3HostedPlugin::bindAudio(ProcessContext& context, int numSamples) noexcept
{
    for (auto i = 0; i < inputBuses.size(); ++i)
    {
        auto* supplied = i < context.inputs.size() && !context.inputs[i].isEmpty()
                             ? &context.inputs[i]
                             : nullptr;
        auto& table = inputTables[i];

        for (auto ch = size_t {0}; ch < table.size(); ++ch)
        {
            auto channel = static_cast<int>(ch);
            table[ch] = supplied != nullptr && channel < supplied->getNumChannels()
                            ? supplied->getChannelPointer(channel)
                            : silence.data();
        }

        inputBuses[i].numChannels = static_cast<int32>(table.size());
        inputBuses[i].silenceFlags = supplied != nullptr ? 0 : allChannelsSilent;
        inputBuses[i].channelBuffers32 = table.data();
    }

    for (auto i = 0; i < outputBuses.size(); ++i)
    {
        auto* supplied = i < context.outputs.size() && !context.outputs[i].isEmpty()
                             ? &context.outputs[i]
                             : nullptr;
        auto& table = outputTables[i];

        for (auto ch = size_t {0}; ch < table.size(); ++ch)
        {
            auto channel = static_cast<int>(ch);
            table[ch] = supplied != nullptr && channel < supplied->getNumChannels()
                            ? supplied->getChannelPointer(channel)
                            : scratch.data();
        }

        outputBuses[i].numChannels = static_cast<int32>(table.size());
        outputBuses[i].silenceFlags = 0;
        outputBuses[i].channelBuffers32 = table.data();
    }

    // A silent input is still read by the plugin: it must hold zeros.
    std::fill(silence.begin(), silence.begin() + numSamples, 0.f);
}

void VST3HostedPlugin::process(ProcessContext& context) noexcept
{
    if (!prepared.load(std::memory_order_acquire))
        return;

    auto numSamples = numSamplesOf(context);

    // setupProcessing() promised no longer block, and the stand-ins are sized to it.
    if (numSamples <= 0 || numSamples > maxBlockSize)
        return;

    bindAudio(context, numSamples);

    auto data = ProcessData();
    // What setupProcessing() was told, as VST3 asks of every block.
    data.processMode = processMode;
    data.symbolicSampleSize = kSample32;
    data.numSamples = numSamples;
    data.numInputs = static_cast<int32>(inputBuses.size());
    data.numOutputs = static_cast<int32>(outputBuses.size());
    data.inputs = inputBuses.empty() ? nullptr : inputBuses.data();
    data.outputs = outputBuses.empty() ? nullptr : outputBuses.data();
    data.inputParameterChanges = &inputChanges;
    data.outputParameterChanges = &outputChanges;
    data.inputEvents = &inputEvents;
    data.outputEvents = &outputEvents;

    fillProcessContext(playheadFor(context.playhead, numSamples, sampleRate));
    continuousSamples += numSamples;
    data.processContext = &vstContext;

    // The audio thread's own values are in already; the host's automation
    // follows them, the message thread's edits follow it and the MIDI follows
    // all three, so at one offset an edit replaces the automation and a
    // controller lands after an edit of the same parameter.
    pushParameterChanges(context.paramChanges, numSamples);
    drainEdits();
    pushMidi(context);

    processor->process(data);

    readOutputParameters();
    readOutputEvents(context);

    countDroppedParameterChanges(inputChanges.takeRefused());
    inputChanges.clear();
    outputChanges.clear();
    outputChanges.takeRefused();
    inputEvents.clear();
    outputEvents.clear();
}

bool VST3HostedPlugin::setParameterFromAudioThread(int index,
                                                   float normalized) noexcept
{
    if (index < 0 || index >= storage.size() || !std::isfinite(normalized)
        || !prepared.load(std::memory_order_acquire))
        return false;

    auto& param = *storage[index];
    auto value = std::clamp(normalized, 0.f, 1.f);

    // At offset 0 a repeat overwrites the point rather than adding one, so the
    // queue's reserved points are enough; a refusal is counted at the block.
    if (!inputChanges.addPoint(param.paramId(), 0, value))
        return false;

    param.store(value);
    param.markChangedByProcessor();
    outputDirty.store(true, std::memory_order_release);
    return true;
}

void VST3HostedPlugin::drainEdits() noexcept
{
    // The edits made off the message thread first, each at its latest value,
    // then the message thread's queue: at offset 0 a later point replaces an
    // earlier one, so the message thread's edit of a parameter wins.
    if (offThreadForProcessor.exchange(false, std::memory_order_acq_rel))
        for (auto& param: storage)
            if (param->takeEditForProcessor())
                inputChanges.addPoint(param->paramId(), 0, param->getValue());

    auto edit = ParamEdit();

    while (pendingEdits.pop(edit))
        inputChanges.addPoint(edit.id, 0, edit.normalized);
}

// VST3 joins a queue's points with lines, the first from the value at sample -1
// (ivstparameterchanges.h). So a step is a point holding the previous value on
// the sample before it, which a point already there (an earlier change's)
// overrides, then the new value; a ramp is a point at its first sample and one
// at its last, both clamped into the block and short of its parameter's next
// change.
void VST3HostedPlugin::pushParameterChanges(const MakeASound::ParameterChanges& changes,
                                            int numSamples) noexcept
{
    for (auto position = 0; position < changes.size(); ++position)
    {
        const auto& change = changes[position];

        if (change.index < 0 || change.index >= storage.size()
            || !std::isfinite(change.value) || !std::isfinite(change.previousValue))
            continue;

        auto first = 0;
        auto last = 0;
        changes.spanOf(position, numSamples, first, last);

        if (last < first)
            continue;

        auto& param = *storage[change.index];
        auto id = param.paramId();
        auto end = change.value;

        if (change.rampSamples <= 0)
        {
            if (first > 0)
                inputChanges.addPointIfFree(
                    id, first - 1, unitValue(change.previousValue));

            inputChanges.addPoint(id, first, unitValue(change.value));
        }
        else
        {
            auto at = [&change](int sample) noexcept
            {
                return unitValue(
                    change.valueAt(std::max(sample, change.sampleOffset)));
            };

            inputChanges.addPointIfFree(id, first, at(first));
            end = at(last);

            if (last > first)
                inputChanges.addPoint(id, last, end);
        }

        param.store(unitValue(end));
        param.markChangedByProcessor();
        outputDirty.store(true, std::memory_order_release);
    }
}

void VST3HostedPlugin::pushMidi(ProcessContext& context) noexcept
{
    auto mapped = [this](int bus, int channel, CtrlNumber number, ParamID& id)
    {
        return midiMapping
               && midiMapping->getMidiControllerAssignment(
                      bus, static_cast<int16>(channel), number, id)
                      == kResultOk;
    };

    auto buses = std::min(context.midiIn.size(), layout.midiInputs.size());

    for (auto bus = 0; bus < buses; ++bus)
    {
        for (const auto& event: context.midiIn[bus])
        {
            auto channel = static_cast<int16>(event.channel & 0x0f);
            auto out = Event();
            out.busIndex = bus;
            out.sampleOffset = event.sampleOffset;

            if (const auto* on = event.asNoteOn())
            {
                out.type = Event::kNoteOnEvent;
                out.noteOn.channel = channel;
                out.noteOn.pitch = static_cast<int16>(on->pitch);
                out.noteOn.velocity = on->velocity;
                out.noteOn.noteId = -1;
                inputEvents.addEvent(out);
            }
            else if (const auto* off = event.asNoteOff())
            {
                out.type = Event::kNoteOffEvent;
                out.noteOff.channel = channel;
                out.noteOff.pitch = static_cast<int16>(off->pitch);
                out.noteOff.velocity = off->velocity;
                out.noteOff.noteId = -1;
                inputEvents.addEvent(out);
            }
            else if (const auto* poly = event.asPolyAftertouch())
            {
                out.type = Event::kPolyPressureEvent;
                out.polyPressure.channel = channel;
                out.polyPressure.pitch = static_cast<int16>(poly->pitch);
                out.polyPressure.pressure = poly->pressure;
                out.polyPressure.noteId = -1;
                inputEvents.addEvent(out);
            }
            else if (const auto* sysEx = event.asSysEx())
            {
                // F0 to F7, as JUCE's host sends it, at any length. The bytes
                // are the input event's own or its buffer's arena, which outlive
                // the block, so nothing is copied.
                if (sysEx->size <= 0)
                    continue;

                out.type = Event::kDataEvent;
                out.data.type = DataEvent::kMidiSysEx;
                out.data.size = static_cast<uint32>(sysEx->size);
                out.data.bytes = sysEx->bytes();
                inputEvents.addEvent(out);
            }
            else
            {
                // Controllers, bend, channel pressure and program change reach a
                // VST3 processor as parameters, through IMidiMapping.
                auto id = ParamID {};
                auto value = 0.0;
                auto found = false;

                if (const auto* cc = event.asControlChange())
                {
                    found = mapped(bus, channel, cc->controller, id);
                    value = cc->value;
                }
                else if (const auto* bend = event.asPitchBend())
                {
                    found = mapped(bus, channel, kPitchBend, id);
                    value = std::clamp((bend->value + 1.f) * 0.5f, 0.f, 1.f);
                }
                else if (const auto* touch = event.asChannelAftertouch())
                {
                    found = mapped(bus, channel, kAfterTouch, id);
                    value = touch->pressure;
                }
                else if (const auto* program = event.asProgramChange())
                {
                    found = mapped(bus, channel, kCtrlProgramChange, id);
                    value = program->program / 127.0;
                }

                if (found)
                    inputChanges.addPoint(id, event.sampleOffset, value);
            }
        }
    }
}

void VST3HostedPlugin::readOutputParameters() noexcept
{
    for (auto i = int32 {0}; i < outputChanges.getParameterCount(); ++i)
    {
        auto* queue = outputChanges.getParameterData(i);

        if (queue == nullptr || queue->getPointCount() <= 0)
            continue;

        // The block's last value is all a cache needs.
        auto offset = int32 {};
        auto value = ParamValue {};
        auto last = queue->getPointCount() - 1;

        if (queue->getPoint(last, offset, value) != kResultTrue)
            continue;

        if (auto* param = findParameter(queue->getParameterId()))
        {
            // The controller is the message thread's: syncEditorWithProcessor().
            param->store(static_cast<float>(value));
            param->markChangedByProcessor();
            outputDirty.store(true, std::memory_order_release);
        }
    }
}

void VST3HostedPlugin::readOutputEvents(ProcessContext& context) noexcept
{
    for (auto i = int32 {0}; i < outputEvents.getEventCount(); ++i)
    {
        auto event = Event();

        if (outputEvents.getEvent(i, event) != kResultOk || event.busIndex < 0
            || event.busIndex >= context.midiOut.size())
            continue;

        auto& target = context.midiOut[event.busIndex];

        // Reserved in prepare(); a full buffer drops rather than grows.
        if (target.size() >= target.capacity())
            continue;

        switch (event.type)
        {
            case Event::kNoteOnEvent:
                target.add(MIDI::Event::noteOn(event.noteOn.channel,
                                               event.noteOn.pitch,
                                               event.noteOn.velocity,
                                               event.sampleOffset));
                break;

            case Event::kNoteOffEvent:
                target.add(MIDI::Event::noteOff(event.noteOff.channel,
                                                event.noteOff.pitch,
                                                event.noteOff.velocity,
                                                event.sampleOffset));
                break;

            case Event::kPolyPressureEvent:
                target.add(MIDI::Event::polyAftertouch(event.polyPressure.channel,
                                                       event.polyPressure.pitch,
                                                       event.polyPressure.pressure,
                                                       event.sampleOffset));
                break;

            case Event::kLegacyMIDICCOutEvent:
                addLegacyController(event.midiCCOut, event.sampleOffset, target);
                break;

            case Event::kDataEvent:
            {
                // Copied (into the bus's arena past the inline size), so the
                // plugin's bytes may go with its list. A dump the arena cannot
                // hold is dropped and counted in the bus's sysExDropped().
                auto size = static_cast<int>(event.data.size);

                if (event.data.type == DataEvent::kMidiSysEx)
                    target.addSysEx(event.data.bytes, size, event.sampleOffset);
                break;
            }

            default:
                break;
        }
    }
}

void VST3HostedPlugin::fillProcessContext(const Playhead& playhead) noexcept
{
    vstContext = VstContext();
    vstContext.sampleRate = sampleRate;

    // The project position is where the playhead is, back at the loop's start
    // each time round; the continuous time is the samples processed, which
    // never jumps.
    vstContext.projectTimeSamples = playhead.sampleTime;
    vstContext.continousTimeSamples = continuousSamples;

    // Every field holds a safe value, the playhead's default where it supplied
    // none (playheadFor()), so a plugin that ignores the flags divides by no
    // zero tempo; only what it supplied is marked valid.
    vstContext.projectTimeMusic = playhead.ppqPosition;
    vstContext.barPositionMusic = playhead.barStartPpq;
    vstContext.tempo = playhead.bpm;
    vstContext.timeSigNumerator = playhead.timeSignature.numerator;
    vstContext.timeSigDenominator = playhead.timeSignature.denominator;
    vstContext.cycleStartMusic = playhead.loopStartPpq;
    vstContext.cycleEndMusic = playhead.loopEndPpq;

    auto state = uint32 {VstContext::kContTimeValid};

    if (playhead.hasPpqPosition)
        state |= VstContext::kProjectTimeMusicValid;

    if (playhead.hasBarStart)
        state |= VstContext::kBarPositionValid;

    if (playhead.hasTempo)
        state |= VstContext::kTempoValid;

    if (playhead.hasTimeSignature)
        state |= VstContext::kTimeSigValid;

    if (playhead.hasLoopPoints)
        state |= VstContext::kCycleValid;

    if (playhead.isPlaying)
        state |= VstContext::kPlaying;

    if (playhead.isRecording)
        state |= VstContext::kRecording;

    if (playhead.isLooping)
        state |= VstContext::kCycleActive;

    vstContext.state = state;
}

void VST3HostedPlugin::syncEditorWithProcessor()
{
    flushEditsToController();

    if (!controller || !outputDirty.exchange(false, std::memory_order_acq_rel))
        return;

    for (auto& param: storage)
        if (param->takeChangedByProcessor())
            controller->setParamNormalized(param->paramId(), param->getValue());
}

void VST3HostedPlugin::parameterEdited(ParamID id, float normalized) noexcept
{
    // Off the message thread the plugin is not called: JUCE's host only ever
    // tells the controller there, and the processor hears it in its block.
    if (!isMessageThread())
    {
        if (auto* param = findParameter(id))
            editedOffMessageThread(*param);

        return;
    }

    // Both halves of a host-side edit: the controller, for the plugin's GUI, and
    // the processor's next block.
    if (controller)
        controller->setParamNormalized(id, normalized);

    pendingEdits.push({id, normalized});
}

void VST3HostedPlugin::editedOffMessageThread(VST3HostedParameter& param) noexcept
{
    // The parameter first, then the summaries, so whoever sees a summary set
    // finds the parameter flagged.
    param.markEditedOffMessageThread();
    offThreadForProcessor.store(true, std::memory_order_release);
    offThreadForController.store(true, std::memory_order_release);
    postControllerFlush();
}

void VST3HostedPlugin::postControllerFlush() noexcept
{
    if (controllerFlushPosted.exchange(true, std::memory_order_acq_rel))
        return;

    // Not the audio thread's (posting allocates): setValue never is. Should the
    // post fail, the next syncEditorWithProcessor() tells the controller.
    try
    {
        auto weak = std::weak_ptr<VST3HostedPlugin*>(self);

        callOnMessageThread(
            [weak]
            {
                if (auto alive = weak.lock())
                {
                    // Cleared before the flush, so an edit flagged during it
                    // posts another.
                    (*alive)->controllerFlushPosted.store(false,
                                                          std::memory_order_release);
                    (*alive)->flushEditsToController();
                }
            });
    }
    catch (...)
    {
        controllerFlushPosted.store(false, std::memory_order_release);
    }
}

void VST3HostedPlugin::flushEditsToController() noexcept
{
    if (!offThreadForController.exchange(false, std::memory_order_acq_rel))
        return;

    for (auto& param: storage)
        if (param->takeEditForController() && controller)
            controller->setParamNormalized(param->paramId(), param->getValue());
}

void VST3HostedPlugin::beginEdit(ParamID id)
{
    auto index = indexOfParamId(id);

    if (auto* listener = hostEditListener(); listener != nullptr && index >= 0)
        listener->beginParameterEdit(index);
}

void VST3HostedPlugin::performEdit(ParamID id, double normalized)
{
    auto value = static_cast<float>(normalized);

    // The controller is the one reporting it; the cache and the processor are
    // what need telling.
    if (auto* param = findParameter(id))
        param->store(value);

    pendingEdits.push({id, value});

    // Last, so a listener reading the parameter back sees the new value.
    auto index = indexOfParamId(id);

    if (auto* listener = hostEditListener(); listener != nullptr && index >= 0)
        listener->performParameterEdit(index, value);
}

void VST3HostedPlugin::endEdit(ParamID id)
{
    auto index = indexOfParamId(id);

    if (auto* listener = hostEditListener(); listener != nullptr && index >= 0)
        listener->endParameterEdit(index);
}

void VST3HostedPlugin::refreshValues()
{
    if (!controller)
        return;

    for (auto& param: storage)
        param->store(
            static_cast<float>(controller->getParamNormalized(param->paramId())));
}

bool VST3HostedPlugin::refreshInfo()
{
    if (!controller)
        return false;

    // By id, not position: nothing promises getParameterInfo's order. A plugin
    // whose parameter SET changed has to be reloaded (kReloadComponent asks for
    // exactly that); swapping parameters here would dangle every index a host
    // holds.
    auto changed = false;

    for (auto i = int32 {0}; i < controller->getParameterCount(); ++i)
    {
        auto info = ParameterInfo();

        if (controller->getParameterInfo(i, info) != kResultOk)
            continue;

        if (auto* param = findParameter(info.id))
            changed = param->updateInfo(info) || changed;
    }

    return changed;
}

void VST3HostedPlugin::restart(int32 flags)
{
    if ((flags & (kParamValuesChanged | kReloadComponent)) != 0)
    {
        refreshValues();
        notifyHostParameterValuesChanged();
    }

    // Reported only when a name moved, so a plugin restarting defensively costs
    // the host nothing.
    if ((flags & (kParamTitlesChanged | kReloadComponent)) != 0 && refreshInfo())
    {
        raiseParameterInfoChanged();
        refreshParameterNames();
    }

    if ((flags & kLatencyChanged) != 0)
    {
        if (processor)
            latency.store(static_cast<int>(processor->getLatencySamples()));

        raiseLatencyChanged();
        notifyHostLatencyChanged();
    }

    // Renegotiating buses means deactivating and preparing again, which is the
    // host's decision.
    if ((flags & kIoChanged) != 0)
        raiseIoChanged();
}

IComponentHandler* VST3HostedPlugin::componentHandlerInterface() const noexcept
{
    return handler.get();
}

std::string VST3HostedPlugin::saveState(StateContext)
{
    if (!component)
        return {};

    auto stream = MemoryStream();

    if (component->getState(&stream) != kResultOk)
        return {};

    auto size = TSize {};
    stream.seek(0, IBStream::kIBSeekEnd, &size);

    return {stream.getData(), static_cast<size_t>(size)};
}

void VST3HostedPlugin::loadState(std::string_view data, StateContext)
{
    if (!component || data.empty())
        return;

    // Edits made off the message thread before the load reach the controller
    // before it, never on top of it.
    flushEditsToController();

    auto stream = MemoryStream();
    auto written = int32 {};
    stream.write(
        const_cast<char*>(data.data()), static_cast<int32>(data.size()), &written);
    stream.seek(0, IBStream::kIBSeekSet, nullptr);
    component->setState(&stream);

    // The controller, a class of its own or the component itself, learns the
    // component's state only from this.
    if (controller)
    {
        stream.seek(0, IBStream::kIBSeekSet, nullptr);
        controller->setComponentState(&stream);
    }

    // The controller now holds values the cache has never seen.
    refreshValues();
}

// VST3Common.h, first in this TU, renames IEditController's getState and
// setState to getEditorState and setEditorState: these are the controller's.
std::string VST3HostedPlugin::saveControllerState()
{
    if (!controller)
        return {};

    auto stream = MemoryStream();

    if (controller->getEditorState(&stream) != kResultOk)
        return {};

    auto size = TSize {};
    stream.seek(0, IBStream::kIBSeekEnd, &size);

    return {stream.getData(), static_cast<size_t>(size)};
}

void VST3HostedPlugin::loadControllerState(const std::string& data)
{
    if (!controller || data.empty())
        return;

    flushEditsToController();

    auto stream = MemoryStream();
    auto written = int32 {};
    stream.write(
        const_cast<char*>(data.data()), static_cast<int32>(data.size()), &written);
    stream.seek(0, IBStream::kIBSeekSet, nullptr);
    controller->setEditorState(&stream);

    refreshValues();
}

} // namespace MakeASound::Hosting
