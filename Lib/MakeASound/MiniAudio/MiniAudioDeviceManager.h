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

    // Probed once and cached.
    const Vector<Backend>& getAvailableBackends();
    Backend getBackend() const;

    // Stops any running stream; device ids from the old backend are invalid after.
    Error setBackend(Backend backendToUse);

    // On failure, recovery keeps retrying unless the config names no device.
    Error start(const StreamConfig& configToUse) override;
    void stop() override;

    bool isRunning() const override;
    Error getLastError() const override;

    int getStreamLatency() const override;
    int getStreamSampleRate() const override;
    int getStreamBlockSize() const override;

    void onCallback(void* output, const void* input, ma_uint32 frameCount);
    void onNotification(ma_device_notification_type type);

    void onInterruption(bool began, bool shouldResume);

    // Any thread, the callback included. It runs on the notifying OS thread, and one
    // notification in flight may still reach the old callback after this returns.
    void setNotificationCallback(const NotificationCallback& cb);

    // Any thread.
    Vector<DeviceNotification> takeNotifications();

    // Also used by a stream backend running beside this one (voice processing).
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

    int idForDevice(const std::string& name, const Vector<int>& usedIds);
    Vector<std::string> idRegistry;

    Error initContext(Backend backendToUse);

    Error setError(Error error);

    // The *Locked variants assume deviceMutex is already held.
    Error startLocked();
    void stopLocked();
    Error openStreamLocked(SessionRequest request);

    void ensureRecoveryThread();
    void requestRecovery();
    void runRecovery();
    bool tryReopen();

    AudioCallbackStatus getCallbackStatus(std::int64_t previousUs,
                                          std::int64_t nowUs,
                                          int frames) const;

    bool isStarved() const;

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

    Buffer inputScratch;
    Buffer outputScratch;

    int captureChannels = 0;
    int playbackChannels = 0;

    int inputFirstChannel = 0;
    int inputChannelCount = 0;
    int outputFirstChannel = 0;
    int outputChannelCount = 0;

    ma_uint64 framesElapsed = 0;

    int routeLatencyFrames = 0;

    std::atomic<bool> stopping {false};

    std::atomic<bool> notificationPending {false};

    std::atomic<bool> streamRunning {false};

    std::atomic<Error> lastError {Error::NoError};

    eacp::Threads::Mutex deviceMutex;

    std::atomic<bool> shouldRun {false};

    std::atomic<bool> interrupted {false};

    OwningPointer<InterruptionWatcher> interruptionWatcher;

    std::atomic<std::int64_t> lastCallbackUs {0};

    eacp::Threads::Mutex notificationMutex;
    Vector<DeviceNotification> pendingNotifications;

    std::shared_ptr<const NotificationCallback> notificationCallback;

    eacp::Threads::Thread recoveryThread {
        eacp::Threads::ThreadOptions {.name = "Audio Recovery"}};
    eacp::Threads::Mutex recoveryMutex;
    eacp::Threads::ConditionVariable recoveryCv;
    bool recoveryRequested = false;
    bool recoveryQuit = false;
};

} // namespace MakeASound::MiniAudio
