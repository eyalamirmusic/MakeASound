#pragma once

#include "PluginDescription.h"
#include "../Audio/Playhead.h"
#include "../Realtime/PendingFlag.h"

#include <atomic>
#include <functional>
#include <string>
#include <string_view>

namespace MakeASound::Hosting
{

class HostedPlugin;

// Makes a hosted plugin's own editor, or null when it has none. The slim hosting
// library draws nothing, so it makes none itself: a host that shows editors links
// MakeASoundHostedEditor and passes its hostedEditors() here.
using HostedEditorFactory = std::function<OwningPointer<Editor>(HostedPlugin&)>;

// What a host tells the plugins it loads, and how it shows them.
struct HostInfo
{
    // The host's name, as a plugin asks it (VST3's IHostApplication).
    std::string name = "MakeASound Host";

    // What createEditor() makes; empty, and a hosted plugin has no editor.
    HostedEditorFactory editors = {};
};

// A third-party plugin, loaded and running in this process: a MakeASound::Plugin,
// so a Processor, so an app runs it with engine.start(config, hosted) and a
// plugin that hosts calls its process() from its own. Never wrapped in a
// PluginWrapper: that adapts OUR plugins to a host, and its added bypass and id
// derivation are wrong for a foreign plugin's parameters.
//
// What Plugin already says holds unchanged: process() on the audio thread,
// allocation-free; prepare(), layouts, saveState/loadState (the plugin's own
// opaque chunk) and createEditor() on the message thread; and the plugin's GUI
// reaches the host as begin/perform/end through the HostEditListener slot, on
// the message thread. parameters() lists the plugin's parameters in its order,
// each with the plugin's own id as its host id (hostedPluginIdentity()) and that
// id in decimal as its id.
//
// Two exceptions, as JUCE's hosts have them (and pluginval's background-thread
// tests use them). A parameter's setValue, a host-side edit, may come from any
// thread but the audio one: an Audio Unit is set on the calling thread
// (AUParameterSet); a VST3 is not called there, the processor's next block
// takes the value and the controller is told on the message thread; a CLAP
// plugin is not called there either (the spec's thread rules), the main-thread
// service queues the value for the next block or flush. And an Audio Unit's
// saveState/loadState may be called from any thread but the audio one, as
// JUCE's AU host does; a VST3's and a CLAP plugin's stay on the message thread
// (JUCE routes a VST3's there, and CLAP's state is main-thread). A parameter
// must outlive the calls made on it, from whatever thread.
//
// The lifecycle is Processor's, plus release(): prepare() (which releases first
// when prepared, so two in a row are legal), process(), reset() and release().
// reset() is Processor's, on the audio thread between blocks, for a gap in the
// stream: it drops the plugin's running state (tails, voices) and keeps the
// spec, the layout and the parameters. A VST3 is told setProcessing(false) then
// (true), the light flush its spec offers on that thread; an Audio Unit
// AudioUnitReset() on its global scope; a CLAP plugin reset(). A no-op while not
// prepared. prepare() tells the plugin whether it renders offline
// (ProcessSpec::isOffline): a VST3 as ProcessSetup::processMode kOffline (and
// each block's ProcessData::processMode), an Audio Unit as
// kAudioUnitProperty_OfflineRender before it is initialized, a CLAP plugin
// through clap.render before it is activated; ProcessContext::isOffline is not
// read, so a host that switches mode prepares again.
//
// The transport a plugin sees is the block's playhead (or the fallback): only
// the fields its has* flags mark reach the plugin as valid (VST3's
// ProcessContext validity flags, CLAP's transport flags), every other field
// carries its safe default (Playhead::withSafeDefaults(): 120 BPM, 4/4, 0), an
// Audio Unit's host callbacks always succeed with those values (and report no
// cycle without loop points), and a looping playhead reports its position
// inside the loop, a VST3's continuous time aside.
//
// Buses: getBusLayout() is the layout the plugin is in now, its default when
// loaded, then what the last prepare() applied. A host lays it out by handing
// prepare() a layout acceptsLayout() takes (supportedLayouts() lists them), the
// plugin's buses in its order, only their channel counts asked for: names,
// isMain and the bus count are the plugin's (a CLAP plugin's audio-ports-config
// entries excepted, which may change the count). A bus with 0 channels is off. An
// aux bus the plugin ships off (activeByDefault false) is switched on by setting
// activeByDefault in the layout handed to prepare(), where a format can switch
// buses (VST3's activateBus); a layout prepare() cannot apply leaves the current
// one. For a VST3 and a CLAP plugin, ask acceptsLayout() while released: their
// specs allow the question only while the plugin is inactive.
//
// process() forwards the context's paramChanges (indices into parameters(),
// normalized, sorted, each change carrying its previousValue) to the plugin at
// their sample offsets, after this block's setParameterFromAudioThread values
// and before the edits queued from the message thread: VST3 as queue points
// (a step as a point at its offset after one holding the previous value, a ramp
// as its two ends), an Audio Unit as AudioUnitScheduleParameters events
// (immediate or ramped), CLAP as CLAP_EVENT_PARAM_VALUE events (a ramp as a step
// every rampStepSamples). The list is read, never cleared: it is the caller's.
// What a format has no room for is counted, never dropped silently
// (takeDroppedParameterChanges()).
//
// Programs are Plugin's numPrograms(), programName(), currentProgram() and
// setCurrentProgram(), answered from the format, as JUCE's hosts read them, all
// on the message thread: a VST3's program-change parameter and the IUnitInfo
// program list of its unit; an Audio Unit's factory presets and present preset;
// a CLAP plugin's presets of kind PLUGIN through its preset-discovery factory
// and clap.preset-load. The names are read once (a list the plugin rebuilds
// later is not re-read); selecting a program re-reads every parameter value and
// tells the HostEditListener they moved. A plugin with none answers 0 and -1.
//
// The rest is here: the hooks only a host needs.
class HostedPlugin : public Plugin
{
public:
    // How many combinations supportedLayouts() asks acceptsLayout() at most.
    static constexpr int maxLayoutProbes = 4096;

    explicit HostedPlugin(PluginDescription descriptionToUse);

    // Message thread, never concurrently with process(): the opposite of
    // prepare(), as JUCE's releaseResources(). The plugin stops and gives up
    // what prepare() set up (a VST3 setProcessing(false), setActive(false) and
    // its buses off; an Audio Unit uninitialized; a CLAP plugin
    // stop_processing() and deactivate()), process() renders nothing (it clears
    // the outputs only where the format already did) and
    // setParameterFromAudioThread() refuses until the next prepare(). Its
    // parameters, state and layout stay. A no-op while not prepared.
    virtual void release() = 0;

    // Whether the last prepare() left the plugin ready to process: false before
    // the first, after release(), and after a prepare() the plugin turned down.
    virtual bool isPrepared() const noexcept = 0;

    // The channel counts from 0 (the bus off) to maxChannels, ascending, that
    // acceptsLayout() takes for audio bus `bus` of one side with the rest of
    // getBusLayout() as it is; for a main bus turned down alone, with the other
    // side's main bus at the same count too (an effect whose input must match
    // its output), as JUCE's Bus::isLayoutSupported asks. Empty for a bus out
    // of range. Message thread.
    Vector<int>
        supportedChannelCounts(bool isInput, int bus, int maxChannels = 8) const;

    // Whole layouts the plugin takes, getBusLayout() first, each one that
    // acceptsLayout() takes and prepare() applies: every combination of the
    // buses' supportedChannelCounts() that acceptsLayout() takes (at most
    // maxLayoutProbes asked), and for a CLAP plugin each audio-ports-config
    // entry too. An Audio Unit's answer is its SupportedNumChannels, which only
    // the main buses vary over. Message thread.
    virtual Vector<BusLayout> supportedLayouts(int maxChannels = 8) const;

    // The scanned description it was loaded from.
    const PluginDescription& description() const noexcept { return described; }

    std::string_view name() const override { return described.name; }

    // A hosted plugin's parameters are its own; its bypass, when it has one, is
    // one of them.
    bool wantsHostBypass() const override { return false; }

    // The plugin's own editor, through the HostInfo::editors it was loaded with:
    // null without one, or when the plugin has no editor. Message thread.
    OwningPointer<Editor> createEditor() override;

    // What createEditor() asks; the loader sets HostInfo::editors.
    void setEditorFactory(HostedEditorFactory factoryToUse);

    // Audio thread, lock-free and allocation-free: a value for the next block,
    // as a host's automation, at offset 0. False when the index is out of range,
    // the plugin is not prepared, or (counted) the format has no room left in
    // this block; a second value for one parameter replaces the first.
    virtual bool setParameterFromAudioThread(int index,
                                             float normalized) noexcept = 0;

    // Message thread: pushes values the plugin's processor reported to its own
    // editor, which cannot be told from the audio thread. Cheap when nothing
    // changed; call it from a UI timer. Nothing breaks if it is never called,
    // but the plugin's GUI goes stale.
    virtual void syncEditorWithProcessor() = 0;

    // Message thread: re-reads one parameter's value from the plugin, for a
    // format whose editor can move a value without telling the host (an Audio
    // Unit's). A no-op where the format always tells.
    virtual void refreshParameterValue(int index);

    // Message thread: the state a format keeps apart from saveState's, for a
    // host that stores both as JUCE's did. A VST3's is its controller's
    // (IEditController::getState), which saveState leaves out; empty when the
    // plugin has no controller or saved nothing, and always for a format with
    // none (an Audio Unit's one ClassInfo is all of it).
    virtual std::string saveControllerState();

    // Gives the plugin back what saveControllerState() returned, then re-reads
    // every parameter value. Call it AFTER loadState(), as JUCE's host does
    // (the component's state, the controller told it, then the controller's
    // own). Empty bytes, or a format with no controller state, do nothing.
    virtual void loadControllerState(const std::string& data);

    // The parameters() index of the plugin's parameter `controllerIndex`, counted
    // as JUCE's host listed them (AudioProcessor::getParameters()), so an index
    // a JUCE host stored (a macro target, a mapping) finds the same parameter
    // here; -1 for one this host does not list or past the end. A VST3: every
    // controller parameter in getParameterInfo order, hidden ones included,
    // which parameters() leaves out. An Audio Unit: its parameter list with a
    // clump's parameters gathered where the clump first appears, the ones
    // neither readable nor writable included. By default the index itself.
    virtual int indexForControllerIndex(int32_t controllerIndex) const noexcept;

    // Once each time the plugin renamed parameters, already re-read into
    // parameters() (names only; ids, order and ranges stay).
    bool takeParameterInfoChanged() noexcept;

    // Once each time the plugin changed its buses: the host must renegotiate the
    // layout and prepare again. An Audio Unit whose set of parameters changed
    // while loaded raises it too; parameters() keeps the set it had, and only a
    // reload lists the new one.
    bool takeIoChanged() noexcept;

    bool takeLatencyChanged() noexcept override;

    // A format with no ramps (CLAP) follows a ramp in paramChanges with a step
    // this many samples apart, the length of the validator's automation
    // sub-blocks.
    static constexpr int rampStepSamples = 32;

    // How many automation values (paramChanges, setParameterFromAudioThread)
    // the format had no room for since the last call, then zero. Any thread.
    // A step past the room is lost; a ramp past it loses its middle first.
    int takeDroppedParameterChanges() noexcept;

    // The transport the plugin sees in a block whose ProcessContext has no valid
    // playhead (an app with no transport). Defaults to stopped at 120 BPM in 4/4;
    // its sample position advances only while it says it is playing, and wraps
    // into its loop while it says it is looping. Its tempo, time signature and
    // loop points reach the plugin as supplied only where its has* flags say so;
    // its musical position and bar start always do. Set it while the plugin is
    // not processing.
    void setFallbackPlayhead(const Playhead& playheadToUse) noexcept;
    const Playhead& fallbackPlayhead() const noexcept { return fallback; }

protected:
    // For the format, from whatever thread the plugin told it on.
    void raiseParameterInfoChanged() noexcept;
    void raiseIoChanged() noexcept;
    void raiseLatencyChanged() noexcept;

    // Audio thread: values the format could not deliver this block.
    void countDroppedParameterChanges(int count) noexcept;

    // The playhead for a block, withSafeDefaults(): the context's when valid,
    // else the fallback at its own position, the musical one and its bar start
    // derived from the samples at its tempo and time signature, which then
    // advances by the block while playing and, while looping with loop points,
    // goes back into the loop once past its end. Audio thread.
    Playhead playheadFor(const Playhead& supplied,
                         int numSamples,
                         double sampleRate) noexcept;

    // Starts the fallback's position over, for prepare().
    void rewindFallbackPlayhead() noexcept { fallbackSampleTime = 0; }

    // Message thread: re-reads every parameter value from the plugin.
    virtual void refreshValues() = 0;

    // Message thread, after the plugin moved values without reporting each.
    void refreshValuesAndNotifyHost();

    // For indexForControllerIndex(): `listed` is each controller parameter's
    // parameters() index or -1, `groupPaths` its group path, both in the
    // plugin's order.
    void setJuceControllerOrder(const Vector<int>& listed,
                                const Vector<Vector<int64_t>>& groupPaths);

    template <typename ParameterIndex>
    int indexOfId(const ParameterIndex& index,
                  typename ParameterIndex::Id id) const noexcept
    {
        return parameters().indexOf(index.find(id));
    }

private:
    PluginDescription described;
    HostedEditorFactory editors;
    Playhead fallback;
    int64_t fallbackSampleTime = 0;
    Vector<int> juceControllerIndices;

    PendingFlag parameterInfoChanged;
    PendingFlag ioChanged;
    PendingFlag latencyChanged;
    std::atomic<int> droppedParameterChanges {0};
};

// What loading a plugin produced: the plugin, or why there is none.
struct LoadResult
{
    static LoadResult failure(std::string error);

    // The plugin, its editors made by host.editors.
    static LoadResult loaded(OwningPointer<HostedPlugin> plugin,
                             const HostInfo& host);

    OwningPointer<HostedPlugin> plugin;
    std::string error;
};

} // namespace MakeASound::Hosting
