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

    // Probed once and remembered, so a JACK server started after the manager was
    // constructed is not picked up; construct another one to look again.
    Vector<Backend> getAvailableBackends() const;

    // Never Unknown once construction succeeded — the default is one of them.
    Backend getBackend() const;

    // Device ids and channel counts are per-API: this stops the stream and drops
    // the config instead of carrying it across, so follow with a fresh default
    // config (getDefaultOutputConfig() or the direction you want) and start(). A
    // backend that won't come up enumerates nothing.
    Error setBackend(Backend backendToUse);

    // One per direction rather than one that guesses: claiming a capture side an app
    // never asked for costs it the microphone permission on every platform that has
    // one. A side the machine doesn't have is left unset, and a config with neither
    // is reported by start() as NO_DEVICES_FOUND rather than opened.
    StreamConfig getDefaultOutputConfig() const;
    StreamConfig getDefaultInputConfig() const;
    StreamConfig getDefaultDuplexConfig() const;

    // Legacy: getDefaultDuplexConfig() under its old name, kept for existing
    // callers. New code asks for a direction.
    StreamConfig getDefaultConfig() const;

    // What the platform's audio session should be while a stream is open. Applied by
    // every open, so setting it after start() takes effect on the next one. Has no
    // effect where hasAudioSession() is false. See AudioSession.h.
    void setSessionConfig(const SessionConfig& sessionConfigToUse) const;
    SessionConfig getSessionConfig() const;

    // A failure leaves no stream running and the manager usable. A config naming a
    // device that is merely busy comes back on its own once it frees up.
    //
    // A config with voiceProcessing.enabled runs on the platform's voice-processing
    // unit instead of miniaudio (Apple only; NOT_SUPPORTED elsewhere, with nothing
    // opened). See VoiceProcessingOptions in DeviceInfo.h.
    Error setConfig(const StreamConfig& configToUse);
    Error start(const StreamConfig& configToUse, const Callback& cb);
    void stop() const;

    // Changes the voice-processing options of the current config. Bypass, gain
    // control, output mute and ducking apply to a running voice-processing stream
    // in place; turning voice processing on or off re-opens the stream, as
    // setConfig would. Before the first start() this only records them.
    Error setVoiceProcessingOptions(const VoiceProcessingOptions& options);

    // Whether the stream that was opened last went to the voice-processing unit.
    bool isUsingVoiceProcessing() const;

    bool isRunning() const;
    Error getLastError() const;

    // Runs on an OS audio thread — on macOS from a Core Audio property listener,
    // and sometimes while recovery holds the device, so calling any other
    // DeviceManager method from it than this one or drainNotifications() can
    // deadlock. Prefer drainNotifications() unless the delivery has to be
    // immediate.
    //
    // Safe to set, replace or clear from any thread at any time. A notification
    // already being delivered may still reach the previous callback, once, after
    // this returns, so keep whatever it captures alive for as long as the manager.
    void setNotificationCallback(const NotificationCallback& cb) const;

    // The same notifications, queued instead of delivered: call this from wherever a
    // host can act on one — a UI timer, an idle callback — and the marshalling every
    // host would otherwise write is already done. Everything since the last call, in
    // order; past 64 undrained the newest are dropped.
    Vector<DeviceNotification> drainNotifications() const;

    // On by default: a device stopped by the OS (sample-rate change, unplug,
    // reclaim) is re-opened automatically. Turn it off to own that decision, e.g.
    // to show "device lost" rather than silently re-opening.
    void setAutoRecover(bool shouldRecover) const;

    // What the device actually runs, which is not always what was asked for. All 0
    // while no stream is open. The latency is in frames and counts the route's own
    // delay as well as the stream's buffering, where the platform will say what that
    // is — see getRouteLatency in DeviceQueries.h.
    int getStreamLatency() const;
    int getStreamSampleRate() const;
    int getStreamBlockSize() const;

private:
    StreamConfig makeDefaultConfig(bool wantsOutput, bool wantsInput) const;
    Error openStream();
    Error openVoiceProcessingStream(const Callback& wrapped);
    void adoptSessionInput();
    VoiceProcessingBackend* ensureVoiceBackend();
    StreamBackend& activeStream() const;

    AudioCallbackInfo prevInfo;
    Callback callback;
    StreamConfig config;

    // What the last open refused before reaching a backend, which therefore has no
    // record of it.
    Error refusal = Error::NoError;
    bool usingVoiceProcessing = false;

    // Declared in this order so the voice backend, which reports through the
    // miniaudio backend's queue, goes first.
    OwningPointer<MiniAudio::DeviceManager> pimpl;
    OwningPointer<VoiceProcessingBackend> voicePimpl;
};

} // namespace MakeASound
