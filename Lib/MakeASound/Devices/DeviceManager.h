#pragma once

#include "AudioSession.h"
#include "../Common/Common.h"
#include "DeviceInfo.h"
#include "AudioSession.h"

namespace MakeASound
{
namespace MiniAudio
{
struct DeviceManager;
}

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

    // Every device's every direction, unmerged. Probes no formats, unlike getDevices().
    Vector<EndpointInfo> getEndpoints() const;

    // Blank for an endpoint that is gone. The device is probed on each call.
    EndpointFormat getEndpointFormat(const EndpointId& endpoint) const;
    EndpointFormat getDefaultEndpointFormat(bool input) const;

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
    // After DeviceLost, either may be called from another thread at once: it waits for
    // the lost stream to close, and for a notification callback still running. Called
    // inside the DeviceLost callback, both change nothing and return INVALID_USE.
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

private:
    friend struct DeviceLossTestAccess;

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

    // Declared first: the voice backend below reports through it.
    OwningPointer<MiniAudio::DeviceManager> pimpl;
    OwningPointer<VoiceProcessingBackend> voicePimpl;
};

} // namespace MakeASound
