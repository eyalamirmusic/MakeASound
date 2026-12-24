#pragma once

#include "MiniAudio-Backend.h"
#include "../Devices/StreamBackend.h"
#include "../Devices/SessionInterruptions.h"

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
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

    Vector<EndpointInfo> getEndpoints();

    // Tells a failed enumeration from a machine without devices.
    Error readEndpoints(Vector<EndpointInfo>& result);

    EndpointFormat getEndpointFormat(const EndpointId& endpoint);
    EndpointFormat getDefaultEndpointFormat(bool input);

    // Probed once and cached.
    const Vector<Backend>& getAvailableBackends();
    Backend getBackend() const;

    // Stops any running stream; device ids from the old backend are invalid after.
    Error setBackend(Backend backendToUse);

    // Closes the open stream first, a lost one included. On failure, recovery keeps
    // retrying unless the config names no device.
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

    // Whether the calling thread is delivering this manager's DeviceLost.
    bool isInsideLossCallback() const noexcept;

    StreamConfig config;

private:
    friend struct DeviceManagerTestAccess;

    DeviceInfo buildDeviceInfo(const ma_device_info& enumInfo,
                               ma_device_type type,
                               int assignedId);
    struct EnumeratedDevices
    {
        // Owned by the context, until the next enumeration.
        std::span<const ma_device_info> playback;
        std::span<const ma_device_info> capture;
    };

    // Refreshes endpoints too.
    Error enumerateDevices(EnumeratedDevices& devices);
    Error refreshDeviceCache();
    void resolveDefaults();

    // Enumerates again for an endpoint not seen yet; nullptr if still absent.
    const Endpoint* findEndpoint(const EndpointId& id);
    EndpointFormat queryEndpointFormat(const ma_device_id* id, bool input);

    // Leaves the id unset for the system default, unless the stream reports losses.
    Error chooseDevice(StreamParameters& params,
                       bool input,
                       std::optional<ma_device_id>& chosen);

    std::optional<ma_device_id> findDefaultDeviceId(bool input);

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

    bool recoversByItself() const;

    // Any thread; leaves closing the device to the recovery thread.
    void reportLoss();
    void closeLostStream();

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
    std::atomic<bool> deviceInitialised {false};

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
    Vector<Endpoint> endpoints;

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

    // The running config's DeviceLossPolicy.
    std::atomic<bool> reportsLoss {false};

    // Until the next start().
    std::atomic<bool> deviceLost {false};

    // One silent check alone is what a machine waking from sleep looks like.
    bool silentAtLastCheck = false;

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
    bool lossRequested = false;
    bool recoveryQuit = false;
};

} // namespace MakeASound::MiniAudio
