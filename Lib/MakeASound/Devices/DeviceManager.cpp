#include "DeviceManager.h"
#include "VoiceProcessing.h"
#include "VoiceProcessingBackend.h"
#include "../MiniAudio/MiniAudioDeviceManager.h"

namespace MakeASound
{

DeviceManager::DeviceManager()
    : pimpl(EA::makeOwned<MiniAudio::DeviceManager>())
{
}

DeviceManager::~DeviceManager()
{
    stop();
}

Vector<DeviceInfo> DeviceManager::getDevices() const
{
    return pimpl->getDevices();
}

DeviceInfo DeviceManager::getDefaultInputDevice() const
{
    return pimpl->getDefaultInputDevice();
}

DeviceInfo DeviceManager::getDefaultOutputDevice() const
{
    return pimpl->getDefaultOutputDevice();
}

Vector<Backend> DeviceManager::getAvailableBackends() const
{
    return pimpl->getAvailableBackends();
}

Backend DeviceManager::getBackend() const
{
    return pimpl->getBackend();
}

Error DeviceManager::setBackend(Backend backendToUse)
{
    if (voicePimpl != nullptr)
        voicePimpl->stop();

    usingVoiceProcessing = false;
    refusal = Error::NoError;

    auto error = pimpl->setBackend(backendToUse);

    // The backend dropped its config; drop ours with it, and the remembered callback
    // shape, so the next stream's first callback reads as dirty rather than being
    // compared against one from a different API.
    config = {};
    prevInfo = {};

    return error;
}

StreamConfig DeviceManager::makeDefaultConfig(bool wantsOutput,
                                              bool wantsInput) const
{
    auto defaultConfig = StreamConfig();

    auto input = wantsInput ? getDefaultInputDevice() : DeviceInfo {};
    auto output = wantsOutput ? getDefaultOutputDevice() : DeviceInfo {};

    // A side the machine doesn't have stays unset: asking for a duplex stream on a
    // desktop with no microphone fails the whole open, taking the outputs down with
    // the input that was never there.
    if (output.hasChannels(false))
        defaultConfig.output = StreamParameters(output, false);

    if (input.hasChannels(true))
        defaultConfig.input = StreamParameters(input, true);

    defaultConfig.sampleRate = pickCompatibleSampleRate(output, input);
    defaultConfig.maxBlockSize = 512;
    defaultConfig.options = StreamOptions {};

    return defaultConfig;
}

StreamConfig DeviceManager::getDefaultOutputConfig() const
{
    return makeDefaultConfig(true, false);
}

StreamConfig DeviceManager::getDefaultInputConfig() const
{
    return makeDefaultConfig(false, true);
}

StreamConfig DeviceManager::getDefaultDuplexConfig() const
{
    return makeDefaultConfig(true, true);
}

StreamConfig DeviceManager::getDefaultConfig() const
{
    return getDefaultDuplexConfig();
}

void DeviceManager::setSessionConfig(const SessionConfig& sessionConfigToUse) const
{
    // Straight onto the backend, like the notification callback: every open reads it
    // there, including the ones recovery drives from its own thread.
    pimpl->sessionConfig = sessionConfigToUse;

    if (voicePimpl != nullptr)
        voicePimpl->sessionConfig = sessionConfigToUse;
}

SessionConfig DeviceManager::getSessionConfig() const
{
    return pimpl->sessionConfig;
}

Error DeviceManager::setConfig(const StreamConfig& configToUse)
{
    stop();
    config = configToUse;
    return openStream();
}

Error DeviceManager::start(const StreamConfig& configToUse, const Callback& cb)
{
    callback = cb;
    return setConfig(configToUse);
}

void DeviceManager::stop() const
{
    pimpl->stop();

    if (voicePimpl != nullptr)
        voicePimpl->stop();
}

Error DeviceManager::setVoiceProcessingOptions(const VoiceProcessingOptions& options)
{
    auto switching = options.enabled != config.voiceProcessing.enabled;
    config.voiceProcessing = options;

    if (!callback)
        return Error::NoError;

    if (!switching && usingVoiceProcessing && voicePimpl != nullptr
        && voicePimpl->isRunning())
        return voicePimpl->setOptions(options);

    return setConfig(config);
}

bool DeviceManager::isUsingVoiceProcessing() const
{
    return usingVoiceProcessing;
}

StreamBackend& DeviceManager::activeStream() const
{
    if (usingVoiceProcessing && voicePimpl != nullptr)
        return *voicePimpl;

    return *pimpl;
}

VoiceProcessingBackend* DeviceManager::ensureVoiceBackend()
{
    if (voicePimpl == nullptr)
    {
        voicePimpl = makeVoiceProcessingBackend();

        if (voicePimpl == nullptr)
            return nullptr;

        // Whatever the host set before this backend existed, and the miniaudio
        // backend's queue for its notifications, so drainNotifications() and the
        // notification callback hear from both.
        voicePimpl->sessionConfig = pimpl->sessionConfig;
        voicePimpl->autoRecover = pimpl->autoRecover.load();

        auto* notifications = pimpl.get();
        voicePimpl->notify = [notifications](DeviceNotification notification)
        { notifications->notifyHost(notification); };
    }

    return voicePimpl.get();
}

void DeviceManager::setNotificationCallback(const NotificationCallback& cb) const
{
    // Straight onto the backend rather than forwarded at openStream, so it survives
    // every re-open and is in place before the first one.
    pimpl->setNotificationCallback(cb);
}

Vector<DeviceNotification> DeviceManager::drainNotifications() const
{
    return pimpl->takeNotifications();
}

void DeviceManager::setAutoRecover(bool shouldRecover) const
{
    pimpl->autoRecover = shouldRecover;

    if (voicePimpl != nullptr)
        voicePimpl->autoRecover = shouldRecover;
}

bool DeviceManager::isRunning() const
{
    return activeStream().isRunning();
}

Error DeviceManager::getLastError() const
{
    if (refusal != Error::NoError)
        return refusal;

    return activeStream().getLastError();
}

int DeviceManager::getStreamLatency() const
{
    return activeStream().getStreamLatency();
}

int DeviceManager::getStreamSampleRate() const
{
    return activeStream().getStreamSampleRate();
}

int DeviceManager::getStreamBlockSize() const
{
    return activeStream().getStreamBlockSize();
}

Error DeviceManager::openStream()
{
    refusal = Error::NoError;

    if (!callback)
        return Error::INVALID_USE;

    auto actualCallback = [this](AudioCallbackInfo& info)
    {
        if (prevInfo != info)
        {
            prevInfo = info;
            info.dirty = true;
        }

        callback(info);
    };

    if (wantsVoiceProcessing(config))
        return openVoiceProcessingStream(actualCallback);

    usingVoiceProcessing = false;
    pimpl->callback = actualCallback;

    return pimpl->start(config);
}

// Refused here, before either backend sees it, rather than handed to miniaudio
// without the processing: see VoiceProcessingOptions for why there is no fallback.
Error DeviceManager::openVoiceProcessingStream(const Callback& wrapped)
{
    usingVoiceProcessing = false;

    adoptSessionInput();

    refusal = validateVoiceProcessingConfig(config);

    if (refusal != Error::NoError)
        return refusal;

    auto* voice = ensureVoiceBackend();

    if (voice == nullptr)
    {
        refusal = Error::NOT_SUPPORTED;
        return refusal;
    }

    usingVoiceProcessing = true;
    voice->callback = wrapped;

    return voice->start(config);
}

// On iOS the route has no input until the session can capture: the context leaves the
// session alone, so a default duplex config read before any capturing stream comes
// back without one, and the voice stream would be refused for a microphone it was
// about to bring up itself. The session decides the route there, so a missing input
// is taken from it once the voice session is active.
void DeviceManager::adoptSessionInput()
{
    if (config.input.has_value() || !hasAudioSession()
        || !isVoiceProcessingAvailable())
        return;

    auto session = makeVoiceSessionConfig(pimpl->sessionConfig);

    if (applySessionConfig(session, {.wantsInput = true, .mayAskUser = true})
        != Error::NoError)
        return;

    if (auto input = getDefaultInputDevice(); input.hasChannels(true))
        config.input = StreamParameters(input, true);
}

} // namespace MakeASound
