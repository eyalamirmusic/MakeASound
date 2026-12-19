#pragma once

#include "CoreMIDI-Backend.h"
#include "../MIDI/MidiBackendWithInputs.h"

#include <eacp/Core/Apple/CFRef.h>
#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Utils/Singleton.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace MakeASound::CoreMIDI
{

struct InputPort
{
    ~InputPort();

    // Core MIDI's receive thread.
    void receive(const MIDIPacketList* list);

    MidiInputPipe pipe;

    // Exactly one of these is set.
    MIDIEndpointRef source {};
    MIDIEndpointRef virtualDestination {};
    MIDIPortRef sharedInputPort {};
};

// The process-wide thread every client lives on; see README.md.
class NotifyLoop
{
public:
    static NotifyLoop& get();

    // Runs `work` on the loop thread and waits for it.
    void call(const std::function<void()>& work);

private:
    friend NotifyLoop& eacp::Singleton::getImmortal<NotifyLoop>();

    NotifyLoop();

    std::atomic<CFRunLoopRef> loop {nullptr};
    MIDIClientRef keepAlive = 0;
};

struct MidiManager;

// The notify block's link to its manager; `owner` is cleared on teardown.
struct NotifyGate
{
    eacp::Threads::Mutex mutex;
    MidiManager* owner {};
};

struct MidiManager : MidiBackendWithInputs<InputPort>
{
    MidiManager();
    ~MidiManager() override;

    bool isAvailable() const override;

    Vector<MidiPortInfo> getInputPorts() override;
    Vector<MidiPortInfo> getOutputPorts() override;

    Error openInput(int portId, const MidiInputCallback& cb) override;
    std::optional<int> openVirtualInput(const std::string& name,
                                        const MidiInputCallback& cb) override;

    Error openOutput(int portId) override;
    Error openVirtualOutput(const std::string& name) override;
    void closeOutput() override;
    bool isOutputOpen() const override;

    Error sendMessage(const std::uint8_t* bytes, std::size_t size) override;

private:
    // NotifyLoop's thread, all three.
    void start();
    void stop();
    void handleNotification(const MIDINotification* message);

    InputPort* createInput(int portId, const MidiInputCallback& cb);
    int resolveInput(int portId);
    int resolveOutput(int portId);

    using MidiBackendWithInputs::record;
    Error record(OSStatus status);

    MIDIClientRef client {};
    MIDIPortRef inputPort {};
    MIDIPortRef outputPort {};

    MIDIEndpointRef destination {};
    MIDIEndpointRef virtualSource {};

    MidiPortRegistry inputRegistry;
    MidiPortRegistry outputRegistry;

    eacp::CFRef<CFRunLoopTimerRef> sweepTimer;

    std::shared_ptr<NotifyGate> gate;

    int nextVirtualPortId {-1};
};

} // namespace MakeASound::CoreMIDI
