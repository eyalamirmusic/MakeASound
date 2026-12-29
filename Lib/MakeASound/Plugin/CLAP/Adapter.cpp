#include "Adapter.h"
#include "Events.h"
#include "Gui.h"
#include "Ports.h"
#include "Presets.h"
#include "State.h"
#include "../Host/BindHostBuses.h"
#include "../Realtime/MessageThread.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <limits>
#include <utility>

namespace MakeASound::CLAP
{

namespace
{
bool init(const clap_plugin* plugin) noexcept
{
    return Adapter::from(plugin)->init();
}

void destroy(const clap_plugin* plugin) noexcept
{
    delete Adapter::from(plugin);
}

bool activate(const clap_plugin* plugin,
              double sampleRate,
              uint32_t minFrames,
              uint32_t maxFrames) noexcept
{
    return Adapter::from(plugin)->activate(sampleRate, minFrames, maxFrames);
}

void deactivate(const clap_plugin* plugin) noexcept
{
    Adapter::from(plugin)->deactivate();
}

bool startProcessing(const clap_plugin* plugin) noexcept
{
    return Adapter::from(plugin)->startProcessing();
}

void stopProcessing(const clap_plugin* plugin) noexcept
{
    Adapter::from(plugin)->stopProcessing();
}

void reset(const clap_plugin* plugin) noexcept
{
    Adapter::from(plugin)->reset();
}

clap_process_status process(const clap_plugin* plugin,
                            const clap_process* data) noexcept
{
    if (data == nullptr)
        return CLAP_PROCESS_ERROR;

    return Adapter::from(plugin)->process(*data);
}

const void* getExtension(const clap_plugin* plugin, const char* id) noexcept
{
    return id != nullptr ? Adapter::from(plugin)->extension(id) : nullptr;
}

void onMainThread(const clap_plugin* plugin) noexcept
{
    Adapter::from(plugin)->onMainThread();
}

uint32_t latencyGet(const clap_plugin* plugin) noexcept
{
    return Adapter::from(plugin)->latency();
}

uint32_t tailGet(const clap_plugin* plugin) noexcept
{
    return Adapter::from(plugin)->tail();
}

bool hardRealtime(const clap_plugin*) noexcept
{
    return false;
}

bool renderSet(const clap_plugin* plugin, clap_plugin_render_mode mode) noexcept
{
    return Adapter::from(plugin)->setRenderMode(mode);
}

void trackInfoChanged(const clap_plugin* plugin) noexcept
{
    Adapter::from(plugin)->trackInfoChanged();
}

constexpr auto latencyExtension = clap_plugin_latency {latencyGet};
constexpr auto tailExtension = clap_plugin_tail {tailGet};
constexpr auto renderExtension = clap_plugin_render {hardRealtime, renderSet};
constexpr auto trackInfoExtension = clap_plugin_track_info {trackInfoChanged};

bool is(const char* id, const char* wanted) noexcept
{
    return std::strcmp(id, wanted) == 0;
}
} // namespace

Adapter::Adapter(const clap_host* hostToUse,
                 const clap_plugin_descriptor* descriptor,
                 OwningPointer<Plugin> plugin,
                 ParameterIdentity identity)
    : host(hostToUse)
    , pluginWrapper(std::move(plugin), PluginFormat::CLAP, identity)
    , moves(pluginWrapper, [this](int index) { return isListed(index); })
{
    clap.desc = descriptor;
    clap.plugin_data = this;
    clap.init = CLAP::init;
    clap.destroy = CLAP::destroy;
    clap.activate = CLAP::activate;
    clap.deactivate = CLAP::deactivate;
    clap.start_processing = CLAP::startProcessing;
    clap.stop_processing = CLAP::stopProcessing;
    clap.reset = CLAP::reset;
    clap.process = CLAP::process;
    clap.get_extension = getExtension;
    clap.on_main_thread = CLAP::onMainThread;

    this->plugin().setHostEditListener(this);

    const auto& list = this->plugin().parameters();
    const auto space = list.identity().clapValues;

    editSlots =
        std::make_unique<EditSlot[]>(static_cast<size_t>(std::max(0, list.size())));
    mappings.reserveAtLeast(list.size());

    for (auto i = 0; i < list.size(); ++i)
        mappings.add(valueMappingFor(list[i], space));

    for (auto index: moves.indices())
        byClapId.add({list.entry(index).clapId, index});

    std::sort(byClapId.begin(),
              byClapId.end(),
              [](const ClapSlot& a, const ClapSlot& b) { return a.id < b.id; });

    midiCursors.resize(pluginWrapper.busLayout().midiOutputs.size());
}

Adapter::~Adapter()
{
    gui.reset();
    detachHostLoop(hostLoop);
    plugin().setHostEditListener(nullptr);
}

Adapter* Adapter::from(const clap_plugin* plugin) noexcept
{
    return static_cast<Adapter*>(plugin->plugin_data);
}

Plugin& Adapter::plugin() noexcept
{
    return pluginWrapper.plugin();
}

PluginWrapper& Adapter::wrapper() noexcept
{
    return pluginWrapper;
}

template <typename Extension>
const Extension* Adapter::hostExtension(const char* id) const noexcept
{
    if (host == nullptr || host->get_extension == nullptr)
        return nullptr;

    return static_cast<const Extension*>(host->get_extension(host, id));
}

bool Adapter::isMainThread() const noexcept
{
    return threadCheck == nullptr || threadCheck->is_main_thread(host);
}

bool Adapter::isAudioThread() const noexcept
{
    return threadCheck == nullptr || threadCheck->is_audio_thread(host);
}

bool Adapter::init() noexcept
{
    try
    {
        adoptHostMessageThread();
    }
    catch (...)
    {
        return false;
    }

    hostParams = hostExtension<clap_host_params>(CLAP_EXT_PARAMS);
    hostState = hostExtension<clap_host_state>(CLAP_EXT_STATE);
    hostLatency = hostExtension<clap_host_latency>(CLAP_EXT_LATENCY);
    hostTail = hostExtension<clap_host_tail>(CLAP_EXT_TAIL);
    threadCheck = hostExtension<clap_host_thread_check>(CLAP_EXT_THREAD_CHECK);
    hostTrackInfo = hostExtension<clap_host_track_info>(CLAP_EXT_TRACK_INFO);

    if (hostTrackInfo == nullptr)
        hostTrackInfo =
            hostExtension<clap_host_track_info>(CLAP_EXT_TRACK_INFO_COMPAT);

    hostPresetLoad = hostExtension<clap_host_preset_load>(CLAP_EXT_PRESET_LOAD);

    if (hostPresetLoad == nullptr)
        hostPresetLoad =
            hostExtension<clap_host_preset_load>(CLAP_EXT_PRESET_LOAD_COMPAT);

    assert(isMainThread());

    // What callAsync queues runs off the host's own loop (Linux).
    attachHostLoop(hostLoop, host);

    try
    {
        // Before the host activates, so the plugin can prepare by host.
        if (host != nullptr && host->name != nullptr)
            pluginWrapper.setHostName(host->name);

        readTrackInfo();
    }
    catch (...)
    {
        return false;
    }

    return true;
}

bool Adapter::activate(double rate, uint32_t, uint32_t maxFrames) noexcept
{
    assert(isMainThread());

    if (active || rate <= 0.0 || maxFrames == 0)
        return false;

    auto blockSize = static_cast<int>(
        std::min(maxFrames, static_cast<uint32_t>(std::numeric_limits<int>::max())));

    try
    {
        pluginWrapper.prepare(
            rate, blockSize, offline.load(std::memory_order_relaxed));
    }
    catch (...)
    {
        return false;
    }

    pluginWrapper.reset();
    sampleRate = rate;
    preparedMaxFrames = blockSize;
    prepared = true;
    active = true;

    // Being activated is the one time a latency change may be told, rather than
    // restarted for.
    pluginWrapper.takeLatencyChanged();
    auto changed = knownLatency.rebase(plugin());
    restartRequested = false;

    if (changed && hostLatency != nullptr)
        hostLatency->changed(host);

    return true;
}

void Adapter::deactivate() noexcept
{
    assert(isMainThread());
    active = false;

    // Before the next activation: the host rescans everything it knows.
    if (std::exchange(mappingsStale, false))
    {
        rebuildMappings();

        if (hostParams != nullptr)
            hostParams->rescan(host, CLAP_PARAM_RESCAN_ALL);
    }
}

bool Adapter::startProcessing() noexcept
{
    pluginWrapper.reset();
    processing = true;
    return true;
}

// Audio thread, where request_flush may not be called: an edit queued while
// processing would otherwise wait for a block that never comes.
void Adapter::stopProcessing() noexcept
{
    processing = false;

    if (editsPending.load() && host != nullptr && !flushOnMainThread.exchange(true))
        host->request_callback(host);
}

void Adapter::reset() noexcept
{
    pluginWrapper.reset();
}

void Adapter::silenceOutputs(const clap_process& data) noexcept
{
    for (auto bus = uint32_t {0}; bus < data.audio_outputs_count; ++bus)
    {
        auto& output = data.audio_outputs[bus];
        clearChannels(output.data32,
                      static_cast<int>(output.channel_count),
                      static_cast<int>(data.frames_count));
    }
}

clap_process_status Adapter::process(const clap_process& data) noexcept
{
    assert(isAudioThread());

    if (!prepared)
    {
        silenceOutputs(data);
        return CLAP_PROCESS_CONTINUE;
    }

    auto numSamples = static_cast<int>(std::min(
        data.frames_count, static_cast<uint32_t>(std::numeric_limits<int>::max())));

    // The wrapper's documented order: parameters, playhead and offline, MIDI,
    // buses, process.
    if (data.in_events != nullptr)
        collectParameters(*data.in_events, numSamples);

    pluginWrapper.applyParameterChanges(numSamples);

    // Not echoed back: neither a value the host sent nor a ramp carried.
    moves.takeAppliedAsBaseline();

    pluginWrapper.setPlayhead(data.transport != nullptr
                                  ? toPlayhead(*data.transport, sampleRate)
                                  : Playhead {});
    pluginWrapper.setOffline(offline.load(std::memory_order_relaxed));

    pluginWrapper.clearMidi();

    if (data.in_events != nullptr)
        collectMidi(*data.in_events, numSamples);

    pluginWrapper.sortMidiInByOffset();

    if (numSamples > 0)
    {
        bindHostBuses(
            pluginWrapper,
            data.audio_inputs,
            static_cast<int>(data.audio_inputs_count),
            data.audio_outputs,
            static_cast<int>(data.audio_outputs_count),
            numSamples,
            [](const clap_audio_buffer& bus)
            {
                return static_cast<int>(
                    std::min(bus.channel_count, uint32_t {1024}));
            },
            [](const clap_audio_buffer& bus) { return bus.data32; });
        pluginWrapper.process();

        // A plugin may write each bus out of order; CLAP's list must not be.
        pluginWrapper.sortMidiOutByOffset();

        for (auto bus = uint32_t {0}; bus < data.audio_outputs_count; ++bus)
            data.audio_outputs[bus].constant_mask = 0;
    }

    if (data.out_events != nullptr)
    {
        emitEdits(*data.out_events);
        emitPluginMoves(*data.out_events);

        if (numSamples > 0)
            emitMidi(*data.out_events, numSamples);
    }

    if (!restartRequested.load() && !knownLatency.isCurrent(plugin()))
        requestLatencyCheck();

    if (tailChangePending.take())
        hostTail->changed(host);

    return CLAP_PROCESS_CONTINUE;
}

const void* Adapter::extension(const char* id) noexcept
{
    if (is(id, CLAP_EXT_PARAMS))
        return paramsExtension();

    if (is(id, CLAP_EXT_STATE))
        return stateExtension();

    if (is(id, CLAP_EXT_STATE_CONTEXT))
        return stateContextExtension();

    if (is(id, CLAP_EXT_AUDIO_PORTS))
        return audioPortsExtension();

    if (is(id, CLAP_EXT_NOTE_PORTS))
        return notePortsExtension();

    if (is(id, CLAP_EXT_LATENCY))
        return &latencyExtension;

    if (is(id, CLAP_EXT_TAIL))
        return &tailExtension;

    if (is(id, CLAP_EXT_RENDER))
        return &renderExtension;

    if (is(id, CLAP_EXT_TRACK_INFO) || is(id, CLAP_EXT_TRACK_INFO_COMPAT))
        return &trackInfoExtension;

    if ((is(id, CLAP_EXT_PRESET_LOAD) || is(id, CLAP_EXT_PRESET_LOAD_COMPAT))
        && plugin().numPrograms() > 0)
        return presetLoadExtension();

    if (const auto* loop = hostLoopExtension(id))
        return loop;

    // No editor at all: no gui, and the host shows its own parameter page.
    if (is(id, CLAP_EXT_GUI) && plugin().hasEditor())
        return guiExtension();

    return nullptr;
}

void Adapter::onMainThread() noexcept
{
    if (latencyCheckPending.exchange(false))
        checkLatency();

    if (flushOnMainThread.exchange(false) && editsPending.load()
        && hostParams != nullptr)
        hostParams->request_flush(host);
}

uint32_t Adapter::latency() noexcept
{
    return static_cast<uint32_t>(knownLatency.read(plugin()));
}

uint32_t Adapter::tail() const noexcept
{
    return tailAs(pluginWrapper.plugin(), std::numeric_limits<uint32_t>::max());
}

bool Adapter::setRenderMode(clap_plugin_render_mode mode) noexcept
{
    if (mode != CLAP_RENDER_REALTIME && mode != CLAP_RENDER_OFFLINE)
        return false;

    auto isOffline = mode == CLAP_RENDER_OFFLINE;

    if (offline.exchange(isOffline) == isOffline || !active)
        return true;

    // As activate() prepares, at the rate and block size it was given; JUCE's
    // wrapper prepares again the same way. The host does not process meanwhile.
    try
    {
        pluginWrapper.prepare(sampleRate, preparedMaxFrames, isOffline);
    }
    catch (...)
    {
        offline = !isOffline;
        return false;
    }

    pluginWrapper.reset();
    return true;
}

void Adapter::trackInfoChanged() noexcept
{
    assert(isMainThread());

    try
    {
        readTrackInfo();
    }
    catch (...)
    {
    }
}

bool Adapter::loadPreset(uint32_t kind,
                         const char* location,
                         const char* key) noexcept
{
    assert(isMainThread());

    auto refuse = [&](const char* message)
    {
        if (hostPresetLoad != nullptr && hostPresetLoad->on_error != nullptr)
            hostPresetLoad->on_error(host, kind, location, key, 0, message);

        return false;
    };

    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location != nullptr)
        return refuse("only the plugin's own programs load");

    const auto program = programOfLoadKey(key);

    if (program < 0 || program >= plugin().numPrograms())
        return refuse("no program has that load key");

    if (!pluginWrapper.selectProgram(program))
        return refuse("the program did not load");

    if (hostPresetLoad != nullptr && hostPresetLoad->loaded != nullptr)
        hostPresetLoad->loaded(host, kind, location, key);

    return true;
}

void Adapter::readTrackInfo()
{
    if (hostTrackInfo == nullptr)
        return;

    auto info = clap_track_info {};

    if (!hostTrackInfo->get(host, &info))
        return;

    auto track = TrackInfo {};
    track.isValid = true;

    if ((info.flags & CLAP_TRACK_INFO_HAS_TRACK_NAME) != 0)
        track.name = std::string(info.name, strnlen(info.name, sizeof(info.name)));

    if ((info.flags & CLAP_TRACK_INFO_HAS_TRACK_COLOR) != 0)
        track.color = {
            info.color.red, info.color.green, info.color.blue, info.color.alpha};

    pluginWrapper.setTrackInfo(std::move(track));
}

void Adapter::checkLatency() noexcept
{
    assert(isMainThread());

    pluginWrapper.takeLatencyChanged();

    // Inactive, the next activation tells the host (host_latency.changed).
    if (!active)
        return;

    if (!knownLatency.hasMoved(plugin()))
        return;

    // The baseline stays what the host knows, so the activation the restart
    // brings tells it; only the first caller restarts.
    if (!restartRequested.exchange(true) && host != nullptr)
        host->request_restart(host);
}

void Adapter::requestLatencyCheck() noexcept
{
    if (host != nullptr && !latencyCheckPending.exchange(true))
        host->request_callback(host);
}

bool Adapter::isListed(int index) const noexcept
{
    return pluginWrapper.plugin().parameters().isListedInCLAP(index);
}

void Adapter::markEditsPending() noexcept
{
    editsPending.store(true);

    // While processing, the next block sends it; otherwise the host flushes.
    if (!processing.load() && hostParams != nullptr)
        hostParams->request_flush(host);
}

void Adapter::beginParameterEdit(int index) noexcept
{
    pluginWrapper.holdParameter(index);

    if (!isListed(index))
        return;

    // Only the outermost of nested gestures reaches the host.
    if (editSlots[static_cast<size_t>(index)].depth++ == 0)
    {
        editSlots[static_cast<size_t>(index)].begins.fetch_add(1);
        markEditsPending();
    }
}

void Adapter::performParameterEdit(int index, float normalized) noexcept
{
    if (isListed(index))
    {
        auto& slot = editSlots[static_cast<size_t>(index)];
        moves.takeAsBaseline(index, normalized);
        slot.value.store(normalized, std::memory_order_relaxed);
        slot.dirty.store(true);
        markEditsPending();
    }

    checkLatency();
}

void Adapter::endParameterEdit(int index) noexcept
{
    if (isListed(index))
    {
        auto& slot = editSlots[static_cast<size_t>(index)];

        if (slot.depth > 0 && --slot.depth == 0)
        {
            slot.ends.fetch_add(1);
            markEditsPending();
        }
    }

    pluginWrapper.releaseParameter(index);
}

void Adapter::latencyChanged() noexcept
{
    checkLatency();
}

void Adapter::tailChanged() noexcept
{
    if (hostTail == nullptr)
        return;

    tailChangePending.raise();

    // Wakes a sleeping plugin; an inactive one must not be activated by it.
    if (active)
        host->request_process(host);
}

bool Adapter::mappingsChanged() const noexcept
{
    const auto& list = pluginWrapper.plugin().parameters();
    const auto space = list.identity().clapValues;

    for (auto i = 0; i < list.size(); ++i)
    {
        auto now = valueMappingFor(list[i], space);
        const auto& given = mappings[i];

        if (now.plain != given.plain || now.stepped != given.stepped
            || now.isEnum != given.isEnum || now.minValue != given.minValue
            || now.maxValue != given.maxValue)
            return true;
    }

    return false;
}

void Adapter::rebuildMappings() noexcept
{
    const auto& list = pluginWrapper.plugin().parameters();
    const auto space = list.identity().clapValues;

    for (auto i = 0; i < list.size(); ++i)
        mappings[i] = valueMappingFor(list[i], space);
}

// A range or steppedness the host was given can change only through a full
// rescan, which CLAP allows only while inactive: now when inactive, otherwise
// after the restart this asks for, at deactivation.
void Adapter::parameterInfoChanged() noexcept
{
    assert(isMainThread());

    if (mappingsChanged())
    {
        if (!active)
        {
            rebuildMappings();

            if (hostParams != nullptr)
                hostParams->rescan(host, CLAP_PARAM_RESCAN_ALL);

            return;
        }

        if (!std::exchange(mappingsStale, true) && host != nullptr)
            host->request_restart(host);
    }

    if (hostParams != nullptr)
        hostParams->rescan(host, CLAP_PARAM_RESCAN_INFO | CLAP_PARAM_RESCAN_TEXT);
}

void Adapter::parameterValuesChanged() noexcept
{
    moves.takeAllAsBaseline();

    if (hostParams != nullptr)
        hostParams->rescan(host, CLAP_PARAM_RESCAN_VALUES);

    checkLatency();
}

void Adapter::stateChanged() noexcept
{
    if (hostState != nullptr)
        hostState->mark_dirty(host);
}

} // namespace MakeASound::CLAP
