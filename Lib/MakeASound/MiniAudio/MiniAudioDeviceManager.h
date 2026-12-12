#pragma once

#include "MiniAudio-Backend.h"
#include "../Devices/StreamBackend.h"
#include "../Devices/SessionInterruptions.h"

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

namespace MakeASound::MiniAudio
{

void audioCallback(ma_device* device,
                   void* output,
                   const void* input,
                   ma_uint32 frameCount);

void deviceNotificationCallback(const ma_device_notification* notification);

struct DeviceManager final : StreamBackend
{
    DeviceManager();
    ~DeviceManager() override;

    Vector<DeviceInfo> getDevices();
    DeviceInfo getDefaultInputDevice();
    DeviceInfo getDefaultOutputDevice();

    // Probed once and remembered: each candidate costs a real connection attempt (a
    // PulseAudio socket, a JACK handshake), and the set is far more stable than the
    // device list.
    const Vector<Backend>& getAvailableBackends();
    Backend getBackend() const;

    // Whatever was running stops: the device and the device cache belong to the old
    // context.
    Error setBackend(Backend backendToUse);

    // On failure the recovery worker keeps retrying in the background, unless the
    // config names no device at all — retrying that would change nothing.
    Error start(const StreamConfig& configToUse) override;
    void stop() override;

    bool isRunning() const override;
    Error getLastError() const override;

    int getStreamLatency() const override;
    int getStreamSampleRate() const override;
    int getStreamBlockSize() const override;

    void onCallback(void* output, const void* input, ma_uint32 frameCount);
    void onNotification(ma_device_notification_type type);

    // The platform's session was interrupted, or the interruption ended (iOS, from
    // our own observer: miniaudio's interruption notifications are dropped).
    void onInterruption(bool began, bool shouldResume);

    // Delivered on whatever OS thread raised the notification, so it is installed
    // under the same lock that guards the queue: a host swapping it races a hotplug
    // otherwise. Callable from any thread, the callback itself included. A
    // notification already past that lock when this is called still goes to the
    // callback it found there, once, possibly after this returns; every later one
    // sees the new callback.
    void setNotificationCallback(const NotificationCallback& cb);

    // Everything queued since the last call, in order, for whatever thread asks.
    Vector<DeviceNotification> takeNotifications();

    // Both delivery paths for one notification. Public so a stream backend running
    // beside this one (voice processing) reports through the same queue and
    // callback the host already reads.
    void notifyHost(DeviceNotification notification);

    StreamConfig config;

private:
    friend struct DeviceManagerTestAccess;

    DeviceInfo buildDeviceInfo(const ma_device_info& enumInfo,
                               ma_device_type type,
                               int assignedId);
    Error refreshDeviceCache();
    void resolveDefaults();
    const ma_device_id* findDeviceId(int makeASoundId) const;

    // Ids have to outlive an enumeration: a host caches a DeviceInfo and opens it
    // later, and a hotplug renumbers every device that came after the one that
    // moved. The name is what a device keeps, so an id is a slot in this registry,
    // handed back to the same name every time it is enumerated. Per-API, like the
    // ids themselves — setBackend clears it.
    int idForDevice(const std::string& name, const Vector<int>& usedIds);
    Vector<std::string> idRegistry;

    // Backend::Unknown brings the context up on miniaudio's default order;
    // currentBackend records which API answered.
    Error initContext(Backend backendToUse);

    Error setError(Error error);

    // The *Locked variants assume deviceMutex is already held.
    Error startLocked();
    void stopLocked();
    // The host's start() may ask the user, recovery doesn't. wantsInput is taken
    // from the config, whatever the request says.
    Error openStreamLocked(SessionRequest request);

    // Own thread: re-opening from the notification callback deadlocks — on macOS it
    // arrives inside a Core Audio property listener, and tearing the device down
    // there waits on the lock the listener itself holds.
    void ensureRecoveryThread();
    void requestRecovery();
    void runRecovery();
    bool tryReopen();

    // miniaudio's data callback carries no status of its own, and the backends that
    // know about xruns handle them internally, so the clock is what is left.
    AudioCallbackStatus getCallbackStatus(std::int64_t previousUs,
                                          std::int64_t nowUs,
                                          int frames) const;

    // Not every way a device dies reaches us as a notification — a driver can stop
    // calling back while the OS still believes the unit is running.
    bool isStarved() const;

    // A device that comes back is the same id but not the same backend handle, and
    // may come back with other channel counts or rates; the config is re-pointed at
    // the fresh cache entry so the re-open negotiates against what is there now.
    void repointConfigToCache();

    ma_context context {};
    bool contextInitialised = false;

    Backend currentBackend = Backend::Unknown;
    Vector<Backend> availableBackends;
    bool backendsProbed = false;

    ma_device device {};
    bool deviceInitialised = false;

    struct CachedDevice
    {
        int id {};
        ma_device_id playbackId {};
        ma_device_id captureId {};
        bool hasPlayback = false;
        bool hasCapture = false;
        DeviceInfo info {};
    };

    Vector<CachedDevice> deviceCache;

    // Planar scratch the callback's Buffers refer to, sized at open for the
    // negotiated block and never grown: a longer period is rejected (silence,
    // and a maxBlockSize in the callback's info past the stream's).
    Buffer inputScratch;
    Buffer outputScratch;

    // Native strides of the interleaved buffers miniaudio passes the callback: the
    // device is opened at full native width and only a slice reaches the user.
    int captureChannels = 0;
    int playbackChannels = 0;

    int inputFirstChannel = 0;
    int inputChannelCount = 0;
    int outputFirstChannel = 0;
    int outputChannelCount = 0;

    ma_uint64 framesElapsed = 0;

    // Read once per open: the property read is a HAL round-trip and the audio
    // callback asks for the latency on every block.
    int routeLatencyFrames = 0;

    // Our own teardown makes the OS report a stop, indistinguishable at the callback
    // from the device going away. Raised across teardown so those are dropped.
    std::atomic<bool> stopping {false};

    // Consumed by the next audio callback to raise AudioCallbackInfo::dirty, so a
    // host with no notification callback still learns the stream changed under it.
    std::atomic<bool> notificationPending {false};

    // A stream is open and started, as opposed to shouldRun, which is what the host
    // asked for: a machine with no device has shouldRun set and this clear.
    std::atomic<bool> streamRunning {false};

    std::atomic<Error> lastError {Error::NoError};

    // Guards the device and the device cache, both touched by the recovery worker.
    eacp::Threads::Mutex deviceMutex;

    // What the host asked for. Recovery re-opens only while true, so a stop() racing
    // a dying device wins and stays stopped.
    std::atomic<bool> shouldRun {false};

    // The session is interrupted: no recovery, no watchdog, until it ends.
    std::atomic<bool> interrupted {false};

    // Null where the platform has no session to interrupt.
    OwningPointer<InterruptionWatcher> interruptionWatcher;

    // Steady-clock microseconds at the last data callback: the watchdog's proof of
    // life, and the gap a dropout shows up in.
    std::atomic<std::int64_t> lastCallbackUs {0};

    // Delivered to the notification callback on whatever OS thread raised them, and
    // queued here for a host thread that would rather not be that thread.
    eacp::Threads::Mutex notificationMutex;
    Vector<DeviceNotification> pendingNotifications;

    // Guarded by notificationMutex. Shared rather than held by value so notifyHost
    // takes its copy without allocating: copying a std::function can, and a
    // notification can come from the audio thread (see the constructor). The last
    // holder destroys it, which is a notifying thread only when the callback was
    // replaced while that thread was delivering to it.
    std::shared_ptr<const NotificationCallback> notificationCallback;

    eacp::Threads::Thread recoveryThread {
        eacp::Threads::ThreadOptions {.name = "Audio Recovery"}};
    eacp::Threads::Mutex recoveryMutex;
    eacp::Threads::ConditionVariable recoveryCv;
    bool recoveryRequested = false;
    bool recoveryQuit = false;
};

} // namespace MakeASound::MiniAudio
