#pragma once

#include "DeviceManager.h"
#include "../Audio/Processor.h"
#include "../MIDI/MidiManager.h"
#include "../MIDI/MidiBlockSync.h"
#include "../Realtime/PendingFlag.h"

#include <atomic>

namespace MakeASound
{

// Host thread only, but for process(). See README.md.
class Engine
{
public:
    Engine(DeviceManager& devices, MidiManager& midi);

    // No MIDI: no platform MIDI client or thread; the MIDI input bus stays empty.
    explicit Engine(DeviceManager& devices);

    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // start() without the stream, for a host that drives process() itself. Drops a
    // pending restart request.
    void prepare(Processor& processor, int sampleRate, int maxBlockSize);

    // Drops the capture side when the layout has no input bus; an unset block size
    // opens at defaultBlockSize. Restarts a running stream.
    Error start(const StreamConfig& config, Processor& processor);

    // Also drops a pending restart request.
    void stop();

    // True once per misfit block process() met. Poll it from a timer.
    bool takeRestartRequest() noexcept;

    // Re-prepares for the shape the stream turned up in and re-opens it. INVALID_USE
    // with no processor bound.
    Error restart();

    bool isRunning() const;

    // False for an Engine made without a MidiManager.
    bool hasMidi() const noexcept { return midi != nullptr; }

    const ProcessSpec& getSpec() const noexcept { return spec; }
    const StreamConfig& getConfig() const noexcept { return config; }

    // Audio thread. A block the spec does not fit is silenced; see restart().
    void process(AudioCallbackInfo& info) noexcept;

    static constexpr int defaultBlockSize = 512;

private:
    Error open(Processor& processorToUse,
               int sampleRate,
               int maxBlockSize,
               int minBlockSize);

    bool fits(const AudioCallbackInfo& info) const noexcept;
    void requestRestart(const AudioCallbackInfo& info) noexcept;
    void bindBuses(AudioCallbackInfo& info) noexcept;
    void drainMidi(const AudioCallbackInfo& info) noexcept;

    DeviceManager& devices;

    MidiManager* midi = nullptr;

    Processor* processor = nullptr;
    ProcessSpec spec;
    StreamConfig config;
    ProcessContext context;
    MidiBlockSync midiSync;

    Vector<float*> inputTable;
    Vector<float*> outputTable;

    Buffer silence;
    Buffer bin;

    // Set on the audio thread, taken on the host thread.
    PendingFlag restartPending;
    std::atomic<int> pendingSampleRate {0};
    std::atomic<int> pendingBlockSize {0};

    // Audio thread only.
    bool silenced = false;
};

} // namespace MakeASound
