#include "DeviceManager.h"
#include "DeviceBackend.h"
#include "DeviceNotifications.h"
#include "VoiceProcessing.h"
#include "VoiceProcessingBackend.h"

namespace MakeASound
{

DeviceManager::DeviceManager()
    : DeviceManager(makeDeviceBackends())
{
}

DeviceManager::DeviceManager(EA::OwnedVector<DeviceBackend>&& backendsToUse)
    : notifications(EA::makeOwned<DeviceNotifications>())
    , deviceBackends(std::move(backendsToUse))
    , activeBackend(&pickDeviceBackend(Backend::Unknown))
{
    for (auto& backend: deviceBackends)
        backend->notify = [&host = *notifications](DeviceNotification notification)
        { host.notify(notification); };
}

DeviceManager::~DeviceManager()
{
    stop();
}

DeviceBackend& DeviceManager::pickDeviceBackend(Backend backendToUse) const
{
    for (auto& backend: deviceBackends)
        if (backend->handles(backendToUse))
            return *backend;

    return *deviceBackends.back();
}

DeviceBackend& DeviceManager::activeDevices() const
{
    return *activeBackend.load();
}

Vector<DeviceInfo> DeviceManager::getDevices() const
{
    return activeDevices().getDevices();
}

DeviceInfo DeviceManager::getDefaultInputDevice() const
{
    return activeDevices().getDefaultInputDevice();
}

DeviceInfo DeviceManager::getDefaultOutputDevice() const
{
    return activeDevices().getDefaultOutputDevice();
}

Vector<Backend> DeviceManager::getAvailableBackends() const
{
    auto& usual = pickDeviceBackend(Backend::Unknown);
    auto available = Vector<Backend> {usual.getAvailableBackends()};

    for (auto& backend: deviceBackends)
        if (backend.get() != &usual)
            available.addFrom(backend->getAvailableBackends());

    return available;
}

Backend DeviceManager::getBackend() const
{
    return activeDevices().getBackend();
}

Error DeviceManager::setBackend(Backend backendToUse)
{
    if (voicePimpl != nullptr)
        voicePimpl->stop();

    usingVoiceProcessing = false;
    refusal = Error::NoError;

    auto& picked = pickDeviceBackend(backendToUse);

    if (&picked != &activeDevices())
        activeDevices().stop();

    activeBackend = &picked;

    auto error = activeDevices().setBackend(backendToUse);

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
    for (auto& backend: deviceBackends)
        backend->sessionConfig = sessionConfigToUse;

    if (voicePimpl != nullptr)
        voicePimpl->sessionConfig = sessionConfigToUse;
}

SessionConfig DeviceManager::getSessionConfig() const
{
    return activeDevices().sessionConfig;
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
    activeDevices().stop();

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

    return activeDevices();
}

VoiceProcessingBackend* DeviceManager::ensureVoiceBackend()
{
    if (voicePimpl == nullptr)
    {
        voicePimpl = makeVoiceProcessingBackend();

        if (voicePimpl == nullptr)
            return nullptr;

        voicePimpl->sessionConfig = activeDevices().sessionConfig;
        voicePimpl->autoRecover = activeDevices().autoRecover.load();
        voicePimpl->notify = activeDevices().notify;
    }

    return voicePimpl.get();
}

void DeviceManager::setNotificationCallback(const NotificationCallback& cb) const
{
    notifications->setCallback(cb);
}

Vector<DeviceNotification> DeviceManager::drainNotifications() const
{
    return notifications->take();
}

void DeviceManager::setAutoRecover(bool shouldRecover) const
{
    for (auto& backend: deviceBackends)
        backend->autoRecover = shouldRecover;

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

Vector<int> DeviceManager::getBlockSizes(const DeviceInfo& device) const
{
    return activeDevices().getBlockSizes(device);
}

bool DeviceManager::hasControlPanel() const
{
    return !usingVoiceProcessing && activeDevices().hasControlPanel();
}

Error DeviceManager::openControlPanel() const
{
    if (!hasControlPanel())
        return Error::NOT_SUPPORTED;

    return activeDevices().openControlPanel();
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
    activeDevices().callback = actualCallback;

    return activeDevices().start(config);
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

    auto session = makeVoiceSessionConfig(activeDevices().sessionConfig);

    if (applySessionConfig(session, {.wantsInput = true, .mayAskUser = true})
        != Error::NoError)
        return;

    if (auto input = getDefaultInputDevice(); input.hasChannels(true))
        config.input = StreamParameters(input, true);
}

} // namespace MakeASound
