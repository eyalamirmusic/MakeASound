#pragma once

#include "AudioSession.h"
#include "../Common/Common.h"
#include "DeviceInfo.h"
#include "AudioSession.h"

#include <atomic>

namespace MakeASound
{
class DeviceBackend;
class DeviceNotifications;
class StreamBackend;
class VoiceProcessingBackend;

class DeviceManager
{
public:
    DeviceManager();
    ~DeviceManager();

    Vector<DeviceInfo> getDevices() const;
    DeviceInfo getDefaultInputDevice() const;
    DeviceInfo getDefaultOutputDevice() const;

    // Probed once; construct another manager to look again.
    Vector<Backend> getAvailableBackends() const;

    // Never Unknown once construction succeeded.
    Backend getBackend() const;

    // Stops the stream and drops the config: follow with a fresh default config and
    // start().
    Error setBackend(Backend backendToUse);

    // A side the machine lacks is left unset; with neither, start() reports
    // NO_DEVICES_FOUND.
    StreamConfig getDefaultOutputConfig() const;
    StreamConfig getDefaultInputConfig() const;
    StreamConfig getDefaultDuplexConfig() const;

    // Legacy alias of getDefaultDuplexConfig(); new code asks for a direction.
    StreamConfig getDefaultConfig() const;

    // Applied by every open, so a change after start() takes effect on the next one.
    void setSessionConfig(const SessionConfig& sessionConfigToUse) const;
    SessionConfig getSessionConfig() const;

    // A failure leaves no stream running; a busy device comes back once it frees up.
    Error setConfig(const StreamConfig& configToUse);
    Error start(const StreamConfig& configToUse, const Callback& cb);
    void stop() const;

    // Applied in place; turning voice processing on or off re-opens the stream.
    Error setVoiceProcessingOptions(const VoiceProcessingOptions& options);

    // Whether the stream that was opened last went to the voice-processing unit.
    bool isUsingVoiceProcessing() const;

    bool isRunning() const;
    Error getLastError() const;

    // Runs on an OS audio thread: call no DeviceManager method from it but this one
    // or drainNotifications(). Any thread may set it; keep captures alive as long as
    // the manager, since the old callback can still fire once after this returns.
    void setNotificationCallback(const NotificationCallback& cb) const;

    // Any thread. Everything since the last call, in order; past 64 undrained, the
    // newest are dropped.
    Vector<DeviceNotification> drainNotifications() const;

    // On by default: a device the OS stops (rate change, unplug) is re-opened.
    void setAutoRecover(bool shouldRecover) const;

    // What the device runs, 0 while no stream is open. Latency is in frames and
    // includes the route's own delay where the platform reports it.
    int getStreamLatency() const;
    int getStreamSampleRate() const;
    int getStreamBlockSize() const;

    // The block sizes to offer for a device of the current backend. An ASIO driver
    // is only asked when it opens, so its answer can change with each open.
    Vector<int> getBlockSizes(const DeviceInfo& device) const;

    // Whether the running stream's driver may have a settings window of its own: a
    // driver without one says so only when first asked to open it.
    bool hasControlPanel() const;

    // Host thread. Returns at once, NOT_SUPPORTED without a control panel. While a
    // driver shows its window modally, everything that closes the stream waits for it.
    Error openControlPanel() const;

private:
    friend struct DeviceBackendTestAccess;

    explicit DeviceManager(EA::OwnedVector<DeviceBackend>&& backendsToUse);

    DeviceBackend& pickDeviceBackend(Backend backendToUse) const;
    DeviceBackend& activeDevices() const;

    StreamConfig makeDefaultConfig(bool wantsOutput, bool wantsInput) const;
    Error openStream();
    Error openVoiceProcessingStream(const Callback& wrapped);
    void adoptSessionInput();
    VoiceProcessingBackend* ensureVoiceBackend();
    StreamBackend& activeStream() const;

    AudioCallbackInfo prevInfo;
    Callback callback;
    StreamConfig config;

    Error refusal = Error::NoError;
    bool usingVoiceProcessing = false;

    // Declared first: every backend below reports through it.
    OwningPointer<DeviceNotifications> notifications;

    EA::OwnedVector<DeviceBackend> deviceBackends;

    // Atomic: another thread may enumerate while the host switches.
    std::atomic<DeviceBackend*> activeBackend;

    OwningPointer<VoiceProcessingBackend> voicePimpl;
};

} // namespace MakeASound
