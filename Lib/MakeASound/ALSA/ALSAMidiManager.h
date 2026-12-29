#pragma once

#include "ALSA-Backend.h"
#include "../MIDI/MidiBackendWithInputs.h"
#include "../Realtime/SPSCQueue.h"

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <optional>

namespace MakeASound::ALSA
{

// Wakes the input thread's poll to park or stop it.
class WakeFd
{
public:
    WakeFd();
    ~WakeFd();

    WakeFd(const WakeFd&) = delete;
    WakeFd& operator=(const WakeFd&) = delete;

    int get() const noexcept { return fd; }

    void signal() noexcept;
    void clear() noexcept;

private:
    int fd {-1};
};

struct InputPort
{
    ~InputPort();

    MidiInputPipe pipe;

    snd_seq_t* seq {};

    // Either a subscription from `source`, or `seqPort`, a virtual port of ours.
    Address source;
    int sharedInputPort {-1};
    int seqPort {-1};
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

    // The shared close, with the input thread parked around it.
    void closeInput(int portId) override;
    void closeAllInputs() override;

    Error openOutput(int portId) override;
    Error openVirtualOutput(const std::string& name) override;
    void closeOutput() override;
    bool isOutputOpen() const override;

    Error sendMessage(const std::uint8_t* bytes, std::size_t size) override;

private:
    // While alive, the host owns the open-port list and the input thread waits.
    struct Parked
    {
        explicit Parked(MidiManager& owner);
        ~Parked();

        Parked(const Parked&) = delete;
        Parked& operator=(const Parked&) = delete;

        MidiManager& manager;
    };

    void start();
    void stop();

    // `timestamped` stamps arrivals from the queue's realtime clock.
    int createPort(const std::string& name, unsigned int caps, bool timestamped);
    void startQueue();

    void runInput();
    void processEvents();
    void handleEvent(const snd_seq_event_t& event);
    void tickPorts();
    InputPort* findPort(const snd_seq_event_t& event);

    void runSweeper();

    // The hotplug pair first, in the order it arrived, then the input flags.
    void publishFlags();

    void park();
    void resume();

    InputPort* createInput(int portId, const MidiInputCallback& cb);

    Address resolveInput(int portId);
    Address resolveOutput(int portId);
    int getSendPort() const;

    using MidiBackendWithInputs::record;
    Error record(int result);

    snd_seq_t* seq {};
    int clientId {-1};

    int inputPort {-1};
    int outputPort {-1};
    int virtualOutputPort {-1};
    int queueId {-1};

    snd_midi_event_t* decoder {};
    snd_midi_event_t* encoder {};

    Address destination;

    MidiPortRegistry inputRegistry;
    MidiPortRegistry outputRegistry;

    Vector<Address> inputAddresses;
    Vector<Address> outputAddresses;

    static constexpr auto hotplugCapacity = 64;

    SPSCQueue<MidiNotification, hotplugCapacity> hotplug;

    WakeFd wake;
    eacp::Threads::Thread inputThread {
        eacp::Threads::ThreadOptions {.name = "ALSA MIDI In"}};

    // Calls notifyHost, so the input thread never takes its lock.
    eacp::Threads::Thread sweeper {
        eacp::Threads::ThreadOptions {.name = "ALSA MIDI Sweep"}};

    std::atomic<bool> running {false};
    std::atomic<bool> parkRequested {false};
    std::atomic<bool> parked {false};

    eacp::Threads::Mutex parkMutex;
    eacp::Threads::ConditionVariable parkSignal;

    eacp::Threads::Mutex sweepMutex;
    eacp::Threads::ConditionVariable sweepSignal;

    MidiTimePoint queueEpoch;

    // Negative, so virtual ids never collide with registry slots.
    int nextVirtualPortId {-1};
};

} // namespace MakeASound::ALSA
