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

Vector<EndpointInfo> DeviceManager::getEndpoints() const
{
    return pimpl->getEndpoints();
}

EndpointFormat DeviceManager::getEndpointFormat(const EndpointId& endpoint) const
{
    return pimpl->getEndpointFormat(endpoint);
}

EndpointFormat DeviceManager::getDefaultEndpointFormat(bool input) const
{
    return pimpl->getDefaultEndpointFormat(input);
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
    if (pimpl->isInsideLossCallback())
        return Error::INVALID_USE;

    stop();
    config = configToUse;
    return openStream();
}

Error DeviceManager::start(const StreamConfig& configToUse, const Callback& cb)
{
    if (pimpl->isInsideLossCallback())
        return Error::INVALID_USE;

    stop();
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
