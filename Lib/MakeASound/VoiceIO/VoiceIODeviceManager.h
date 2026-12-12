#pragma once

#include "VoiceIOPlatform.h"
#include "../Devices/VoiceProcessingBackend.h"

#include <AudioToolbox/AudioToolbox.h>

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <cstdint>
#include <vector>

namespace MakeASound::VoiceIO
{

// Single producer, single consumer, mono. The unit's input callback writes the
// processed microphone and its render callback reads it: they normally run on the
// same IO thread, one after the other, but nothing here relies on it.
class MonoFifo
{
public:
    explicit MonoFifo(int capacityToUse);

    // Drops what does not fit and says so.
    bool write(const float* source, int frames) noexcept;

    // Fills the shortfall with silence. Returns how many frames were real.
    int read(float* destination, int frames) noexcept;

    int getAvailable() const noexcept;

    // Throws away the oldest frames so no more than `frames` remain.
    void trimTo(int frames) noexcept;

    void reset() noexcept;

private:
    std::vector<float> storage;
    int capacity = 0;
    std::atomic<std::uint64_t> writePosition {0};
    std::atomic<std::uint64_t> readPosition {0};
};

// The voice-processing stream: one kAudioUnitSubType_VoiceProcessingIO unit with
// its input element (1) and output element (0) both enabled. The input callback
// renders the processed microphone into a FIFO; the render callback hands it to the
// host's callback, in blocks of at most the config's maxBlockSize, with the output
// the host fills.
//
// Recovery mirrors the miniaudio backend: a worker thread re-opens after the unit
// stops on its own, a device goes away, a new default appears on macOS, an
// interruption ends asking to resume or the media services reset, and a watchdog
// catches a unit that goes quiet without saying so.
class DeviceManager final : public VoiceProcessingBackend
{
public:
    DeviceManager();
    ~DeviceManager() override;

    Error start(const StreamConfig& configToUse) override;
    void stop() override;

    bool isRunning() const override;
    Error getLastError() const override;

    int getStreamLatency() const override;
    int getStreamSampleRate() const override;
    int getStreamBlockSize() const override;

    Error setOptions(const VoiceProcessingOptions& options) override;

    OSStatus onInput(AudioUnitRenderActionFlags* flags,
                     const AudioTimeStamp* timeStamp,
                     UInt32 frames);

    OSStatus onRender(AudioUnitRenderActionFlags* flags,
                      const AudioTimeStamp* timeStamp,
                      UInt32 frames,
                      AudioBufferList* output);

    void onUnitRunningChanged(AudioUnit changedUnit);
    void onPlatformEvent(PlatformEvent event);

private:
    friend struct DeviceManagerTestAccess;

    Error setError(Error error);

    Error openLocked();
    void closeLocked();
    Error configureUnitLocked(int rate);
    Error applyOptionsLocked(const VoiceProcessingOptions& options);
    int resolveSampleRateLocked() const;

    void report(DeviceNotification notification);

    void ensureRecoveryThread();
    void requestRecovery();
    void runRecovery();
    bool tryReopen();
    bool isStarved() const;

    StreamConfig config;

    AudioUnit unit = nullptr;
    OwningPointer<PlatformWatcher> watcher;

    int sampleRate = 0;
    int blockSize = 0;
    int outputChannels = 0;
    int unitOutputChannels = 0;
    int latencyFrames = 0;
    std::uint64_t framesElapsed = 0;

    MonoFifo fifo;
    std::vector<float> inputRender;
    Buffer inputScratch;
    Buffer outputScratch;

    std::atomic<bool> overflowed {false};
    std::atomic<bool> notificationPending {false};
    std::atomic<bool> streamRunning {false};
    std::atomic<bool> stopping {false};
    std::atomic<bool> interrupted {false};
    std::atomic<bool> shouldRun {false};
    std::atomic<Error> lastError {Error::NoError};
    std::atomic<std::int64_t> lastCallbackUs {0};

    eacp::Threads::Mutex deviceMutex;

    eacp::Threads::Thread recoveryThread {
        eacp::Threads::ThreadOptions {.name = "VoiceIO Recovery"}};
    eacp::Threads::Mutex recoveryMutex;
    eacp::Threads::ConditionVariable recoveryCv;
    bool recoveryRequested = false;
    bool recoveryQuit = false;
};

} // namespace MakeASound::VoiceIO
