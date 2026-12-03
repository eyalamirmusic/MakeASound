#pragma once

// VST3-only: the hosted plugin's SDK side, for code that has to reach the plugin
// itself (a hosted editor, a host nested in another host, a test standing in for
// the plugin's GUI). Include after VST3Common.h; everything else goes through
// HostedPlugin.

#include "../HostedPlugin.h"
#include "../../Realtime/SPSCQueue.h"
#include "VST3HostedParameter.h"
#include "VST3ParameterChanges.h"
#include "VST3RunLoop.h"

#include <public.sdk/source/vst/hosting/eventlist.h>
#include <public.sdk/source/vst/hosting/module.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivsthostapplication.h>
#include <pluginterfaces/vst/ivstmidicontrollers.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>

#include <atomic>
#include <memory>
#include <vector>

namespace MakeASound::Hosting
{

// A loaded VST3 plugin: single-component or dual (its controller a class of its
// own, the two connected and the controller given the component's state before
// anything else asks it). The module stays loaded while the plugin lives.
//
// A host-side edit (a parameter's setValue) may come from any thread but the
// audio one, as JUCE's VST3 host takes one. On the message thread it is sent to
// the controller at once and queued for the processor's next block. From
// another thread the plugin is not called at all: the value is flagged per
// parameter, the processor's next block takes it (the latest value of each,
// at offset 0), and the controller is told on the message thread, by a call
// posted there or the next syncEditorWithProcessor(), whichever comes first
// (JUCE's EditControllerParameterDispatcher, which flushes on a 60 Hz timer).
// loadState() and loadControllerState() tell the controller what is flagged
// before they load, so an edit made before them never lands on top of them
// there. State, like everything else here, stays on the message thread.
class VST3HostedPlugin
    : public HostedPlugin
    , private VST3ParameterSink
{
public:
    VST3HostedPlugin(
        PluginDescription description,
        std::shared_ptr<::VST3::Hosting::Module> moduleToUse,
        Steinberg::IPtr<Steinberg::Vst::IHostApplication> hostToUse,
        Steinberg::IPtr<VST3RunLoop> runLoopToUse,
        Steinberg::IPtr<Steinberg::Vst::IComponent> componentToUse,
        Steinberg::IPtr<Steinberg::Vst::IEditController> controllerToUse,
        bool separateControllerToUse);

    ~VST3HostedPlugin() override;

    BusLayout getBusLayout() const override { return layout; }
    bool acceptsLayout(const BusLayout& proposed) const override;

    void prepare(const ProcessSpec& spec) override;
    void process(ProcessContext& context) noexcept override;
    void reset() noexcept override;
    void release() override;

    bool isPrepared() const noexcept override
    {
        return prepared.load(std::memory_order_acquire);
    }

    int latencySamples() const noexcept override;
    int tailSamples() const noexcept override;

    // The component's own chunk, opaque; the context is not the plugin's to see.
    std::string saveState(StateContext context) override;
    void loadState(std::string_view data, StateContext context) override;

    // The controller's own getState/setState, which saveState and loadState
    // leave out. A single-component plugin answers them too, through the
    // same object; most write nothing.
    std::string saveControllerState() override;
    void loadControllerState(const std::string& data) override;

    // Programs, as JUCE's host reads them: the controller's program-change
    // parameter (the first with kIsProgramChange) and the names of the program
    // list its unit carries in IUnitInfo (the component's, else the
    // controller's; the root unit's list when its own unit has none), read once
    // when loaded. With no such list, each of the parameter's steps named by
    // its own text. None without a program-change parameter. The current
    // program is the parameter's value over the count; selecting one sets it
    // as a host edit (the controller, and the processor's next block), then
    // re-reads every value. Message thread.
    int numPrograms() const override { return programNames.size(); }
    std::string programName(int index) const override;
    int currentProgram() const override;
    void setCurrentProgram(int index) override;

    bool setParameterFromAudioThread(int index, float normalized) noexcept override;
    void syncEditorWithProcessor() override;

    // The plugin's controller, which an editor asks for its view. Null when the
    // plugin has none.
    Steinberg::Vst::IEditController* editController() const noexcept
    {
        return controller.get();
    }

    // The context the plugin was initialised with, which answers the run loop
    // on Linux.
    Steinberg::Vst::IHostApplication* hostContext() const noexcept
    {
        return hostApplication.get();
    }

    // What this host installed on the controller: what the plugin's own GUI
    // calls when the user turns a knob. A host nested in another passes it on,
    // and a test stands in for that GUI through it.
    Steinberg::Vst::IComponentHandler* componentHandlerInterface() const noexcept;

    bool hasSeparateController() const noexcept { return separateController; }

    // The parameter carrying `id`, or -1.
    int indexOfParamId(Steinberg::Vst::ParamID id) const noexcept;

    // A JUCE host's parameter index as a parameters() index: JUCE counted every
    // controller parameter, hidden ones included, in getParameterInfo order
    // regrouped by unit (Compat::juceParameterTreeOrder), which is plain
    // getParameterInfo order unless a unit's parameters are interleaved with
    // others. -1 for a hidden one, one whose info the plugin refused, or past
    // the end.
    int indexForControllerIndex(int32_t controllerIndex) const noexcept override;

private:
    struct ComponentHandler;
    friend struct ComponentHandler;

    struct HostedGroup : ParameterGroup
    {
        void addAll(Vector<OwningPointer<VST3HostedParameter>>& params)
        {
            add(params);
        }
    };

    // A (ParamID, normalized) pair on its way to the processor's next block.
    struct ParamEdit
    {
        Steinberg::Vst::ParamID id = 0;
        float normalized = 0.f;
    };

    void readBusLayout();
    void buildParameters();
    void readPrograms();
    bool applyArrangement(const BusLayout& proposed) const;
    void activateBuses(bool active);
    void stopProcessing();

    void parameterEdited(Steinberg::Vst::ParamID id,
                         float normalized) noexcept override;

    // An edit from off the message thread: flagged, and a call posted to the
    // message thread to tell the controller (at most one at a time).
    void editedOffMessageThread(VST3HostedParameter& param) noexcept;
    void postControllerFlush() noexcept;

    // Message thread: tells the controller the values edited off it.
    void flushEditsToController() noexcept;

    void beginEdit(Steinberg::Vst::ParamID id);
    void performEdit(Steinberg::Vst::ParamID id, double normalized);
    void endEdit(Steinberg::Vst::ParamID id);
    void restart(Steinberg::int32 flags);

    void refreshValues();
    bool refreshInfo();

    VST3HostedParameter* findParameter(Steinberg::Vst::ParamID id) const noexcept;

    void bindAudio(ProcessContext& context, int numSamples) noexcept;
    void drainEdits() noexcept;
    void pushParameterChanges(const ParameterChanges& changes, int numSamples) noexcept;
    void pushMidi(ProcessContext& context) noexcept;
    void readOutputParameters() noexcept;
    void readOutputEvents(ProcessContext& context) noexcept;
    void fillProcessContext(const Playhead& playhead) noexcept;

    std::shared_ptr<::VST3::Hosting::Module> module;
    Steinberg::IPtr<Steinberg::Vst::IHostApplication> hostApplication;
    Steinberg::IPtr<VST3RunLoop> runLoop;
    Steinberg::IPtr<Steinberg::Vst::IComponent> component;
    Steinberg::IPtr<Steinberg::Vst::IAudioProcessor> processor;
    Steinberg::IPtr<Steinberg::Vst::IEditController> controller;
    Steinberg::IPtr<Steinberg::Vst::IMidiMapping> midiMapping;
    Steinberg::IPtr<ComponentHandler> handler;
    bool separateController = false;

    BusLayout layout;

    Vector<OwningPointer<VST3HostedParameter>> storage;
    HostedGroup group;

    // By ParamID, so the audio thread resolves an id with a binary search.
    Vector<VST3HostedParameter*> byId;

    // Per controller parameter, its storage index or -1.
    Vector<int> controllerIndices;

    // The program-change parameter and the program names (readPrograms()).
    Steinberg::Vst::ParamID programParamId = Steinberg::Vst::kNoParamId;
    Vector<std::string> programNames;

    // Fixed room, reserved in prepare(): a block never grows them.
    VST3ParameterChanges inputChanges;
    VST3ParameterChanges outputChanges;
    Steinberg::Vst::EventList inputEvents;
    Steinberg::Vst::EventList outputEvents;

    // Sized in prepare() and only re-pointed per block. A channel the caller did
    // not supply reads `silence` or writes `scratch`: a VST3 plugin may touch
    // every channel of every bus it declares.
    Vector<Steinberg::Vst::AudioBusBuffers> inputBuses;
    Vector<Steinberg::Vst::AudioBusBuffers> outputBuses;
    Vector<std::vector<float*>> inputTables;
    Vector<std::vector<float*>> outputTables;
    std::vector<float> silence;
    std::vector<float> scratch;

    Steinberg::Vst::ProcessContext vstContext {};

    // Message thread to audio thread, drained at the top of each block.
    static constexpr int editQueueCapacity = 1024;
    SPSCQueue<ParamEdit, editQueueCapacity> pendingEdits;

    // Set after a parameter was flagged by an edit off the message thread
    // (VST3HostedParameter::markEditedOffMessageThread), so the audio thread
    // and the message thread look through the parameters only when there is
    // something to find; and whether a flush is posted to the message thread.
    std::atomic<bool> offThreadForProcessor {false};
    std::atomic<bool> offThreadForController {false};
    std::atomic<bool> controllerFlushPosted {false};

    // Shared with the flush posted to the message loop, which checks it is
    // still set before reaching this object.
    std::shared_ptr<VST3HostedPlugin*> self;

    double sampleRate = 0.0;
    int maxBlockSize = 0;

    // The ProcessSetup::processMode the last prepare() set, kOffline for a
    // ProcessSpec::isOffline one; every block's ProcessData carries it too.
    Steinberg::int32 processMode = Steinberg::Vst::kRealtime;

    // Samples processed since prepare(): ProcessContext::continousTimeSamples,
    // which runs on while the project position loops.
    int64_t continuousSamples = 0;

    std::atomic<int> latency {0};
    std::atomic<bool> outputDirty {false};
    std::atomic<bool> prepared {false};

    bool active = false;
    bool processing = false;
};

} // namespace MakeASound::Hosting
