#include "MiniAudioDeviceManager.h"
#include "CustomBackend.h"
#include "../Devices/DeviceQueries.h"
#include "../Devices/SessionInterruptions.h"
#include "../Common/Clock.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Utils/Time.h>

#include <algorithm>

namespace MakeASound::MiniAudio
{

namespace
{
constexpr auto kRecoveryRetryInterval = eacp::Time::MS {250};

constexpr auto kWatchdogInterval = eacp::Time::MS {250};
constexpr auto kStarvationTimeoutUs = std::int64_t {1000000};

constexpr auto kDropoutMarginUs = std::int64_t {1000};

constexpr auto kMaxPendingNotifications = 64;

thread_local const DeviceManager* managerReportingLoss = nullptr;

class LossCallbackScope
{
public:
    explicit LossCallbackScope(const DeviceManager* manager) noexcept
        : outer(managerReportingLoss)
    {
        managerReportingLoss = manager;
    }

    ~LossCallbackScope() { managerReportingLoss = outer; }

    LossCallbackScope(const LossCallbackScope&) = delete;
    LossCallbackScope& operator=(const LossCallbackScope&) = delete;

private:
    const DeviceManager* outer;
};

ma_device_config makeDeviceConfig(const StreamConfig& streamConfig,
                                  const ma_device_id* playbackId,
                                  const ma_device_id* captureId,
                                  int nativePlaybackChannels,
                                  int nativeCaptureChannels)
{
    auto wantsPlayback = streamConfig.output.has_value();
    auto wantsCapture = streamConfig.input.has_value();

    auto type = ma_device_type_playback;

    if (wantsPlayback && wantsCapture)
        type = ma_device_type_duplex;
    else if (wantsCapture)
        type = ma_device_type_capture;

    auto config = ma_device_config_init(type);

    config.sampleRate = static_cast<ma_uint32>(streamConfig.sampleRate);
    config.periodSizeInFrames = static_cast<ma_uint32>(streamConfig.maxBlockSize);

    config.aaudio.noAutoStartAfterReroute = MA_TRUE;

    if (wantsPlayback)
    {
        config.playback.pDeviceID = playbackId;
        config.playback.format = ma_format_f32;
        config.playback.channels = static_cast<ma_uint32>(nativePlaybackChannels);
    }

    if (wantsCapture)
    {
        config.capture.pDeviceID = captureId;
        config.capture.format = ma_format_f32;
        config.capture.channels = static_cast<ma_uint32>(nativeCaptureChannels);
    }

    if (streamConfig.options.has_value())
    {
        const auto& options = streamConfig.options.value();

        if (options.numberOfBuffers > 0)
            config.periods = static_cast<ma_uint32>(options.numberOfBuffers);

        if (options.flags.minimizeLatency)
        {
            config.periods = 2;
            config.performanceProfile = ma_performance_profile_low_latency;
        }

        if (options.flags.hogDevice)
        {
            config.playback.shareMode = ma_share_mode_exclusive;
            config.capture.shareMode = ma_share_mode_exclusive;
        }
    }

    return config;
}

void deinterleaveSlice(
    const float* src, Buffer& dst, int srcChannels, int firstChannel, int frames)
{
    for (auto ch = 0; ch < dst.getNumChannels(); ++ch)
    {
        auto* channel = dst.getChannelPointer(ch);

        for (auto frame = 0; frame < frames; ++frame)
            channel[frame] = src[frame * srcChannels + (firstChannel + ch)];
    }
}

void interleaveSlice(
    const Buffer& src, float* dst, int dstChannels, int firstChannel, int frames)
{
    for (auto ch = 0; ch < src.getNumChannels(); ++ch)
    {
        auto* channel = src.getChannelPointer(ch);

        for (auto frame = 0; frame < frames; ++frame)
            dst[frame * dstChannels + (firstChannel + ch)] = channel[frame];
    }
}
} // namespace

DeviceManager::DeviceManager()
{
    pendingNotifications.reserve(kMaxPendingNotifications);

    initContext(Backend::Unknown);

    interruptionWatcher =
        watchInterruptions([this](bool began, bool shouldResume)
                           { onInterruption(began, shouldResume); });
}

Error DeviceManager::initContext(Backend backendToUse)
{
    auto requested = getMaBackend(backendToUse);
    auto named = backendToUse != Backend::Unknown;

    auto contextConfig = ma_context_config_init();

    contextConfig.coreaudio.sessionCategory = ma_ios_session_category_none;
    contextConfig.coreaudio.noAudioSessionActivate = MA_TRUE;
    contextConfig.coreaudio.noAudioSessionDeactivate = MA_TRUE;

    setCustomBackend(contextConfig);

    auto order = getDefaultBackendOrder(getCustomBackend());
    auto* backends = named ? &requested : order.empty() ? nullptr : order.data();
    auto count = named ? 1u : static_cast<ma_uint32>(order.size());

    auto result = ma_context_init(backends, count, &contextConfig, &context);

    if (result != MA_SUCCESS)
    {
        currentBackend = Backend::Unknown;
        return setError(getError(result));
    }

    contextInitialised = true;

    currentBackend = MiniAudio::getBackend(context.backend);

    return setError(Error::NoError);
}

const Vector<Backend>& DeviceManager::getAvailableBackends()
{
    if (!backendsProbed)
    {
        availableBackends = probeAvailableBackends();
        backendsProbed = true;
    }

    return availableBackends;
}

Backend DeviceManager::getBackend() const
{
    return currentBackend;
}

Error DeviceManager::setBackend(Backend backendToUse)
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    shouldRun = false;
    stopLocked();
    deviceLost = false;

    deviceCache.clear();
    endpoints.clear();
    idRegistry.clear();
    config = {};

    if (contextInitialised)
    {
        ma_context_uninit(&context);
        contextInitialised = false;
    }

    return initContext(backendToUse);
}

DeviceManager::~DeviceManager()
{
    interruptionWatcher = {};

    {
        auto lock = eacp::Threads::ScopedLock(recoveryMutex);
        recoveryQuit = true;
    }

    recoveryCv.notifyAll();
    recoveryThread.join();

    stop();

    if (contextInitialised)
    {
        ma_context_uninit(&context);
        contextInitialised = false;
    }
}

DeviceInfo DeviceManager::buildDeviceInfo(const ma_device_info& enumInfo,
                                          ma_device_type type,
                                          int assignedId)
{
    auto isPlayback = type == ma_device_type_playback;

    auto info = DeviceInfo {};
    info.id = assignedId;
    info.name = enumInfo.name;
    info.backend = currentBackend;

    if (isPlayback)
        info.isDefaultOutput = enumInfo.isDefault != 0;
    else
        info.isDefaultInput = enumInfo.isDefault != 0;

    if (auto native = getNativeFormat(!isPlayback))
    {
        if (isPlayback)
            info.outputChannels = native->channels;
        else
            info.inputChannels = native->channels;

        info.sampleRates = native->sampleRates.empty()
                               ? Vector<int> {native->sampleRate}
                               : native->sampleRates;
        info.preferredSampleRate = native->sampleRate;
        info.currentSampleRate = native->sampleRate;

        return info;
    }

    auto detailed = ma_device_info {};
    auto result =
        ma_context_get_device_info(&context, type, &enumInfo.id, &detailed);

    auto& source = (result == MA_SUCCESS) ? detailed : enumInfo;

    info.name = source.name;

    auto channels = collectChannelCount(source);

    if (isPlayback)
        info.outputChannels = channels;
    else
        info.inputChannels = channels;

    info.sampleRates = collectSampleRates(source);
    info.preferredSampleRate = pickPreferredSampleRate(info.sampleRates);

    auto current = getCurrentSampleRate(info);
    info.currentSampleRate = current > 0 ? current : info.preferredSampleRate;

    return info;
}

Error DeviceManager::setError(Error error)
{
    lastError = error;
    return error;
}

int DeviceManager::idForDevice(const std::string& name, const Vector<int>& usedIds)
{
    for (auto i = 0; i < idRegistry.size(); ++i)
        if (idRegistry[i] == name && !usedIds.contains(i))
            return i;

    idRegistry.add(name);

    return idRegistry.getLastElementIndex();
}

Error DeviceManager::enumerateDevices(EnumeratedDevices& devices)
{
    endpoints.clear();

    if (!contextInitialised)
        return setError(Error::SYSTEM_ERROR);

    ma_device_info* playbackInfos = nullptr;
    auto playbackCount = ma_uint32 {0};
    ma_device_info* captureInfos = nullptr;
    auto captureCount = ma_uint32 {0};

    auto result = ma_context_get_devices(
        &context, &playbackInfos, &playbackCount, &captureInfos, &captureCount);

    if (result != MA_SUCCESS)
        return setError(getError(result));

    devices.playback = {playbackInfos, playbackCount};
    devices.capture = {captureInfos, captureCount};
    endpoints = collectEndpoints(context.backend, devices.playback, devices.capture);

    return Error::NoError;
}

Error DeviceManager::refreshDeviceCache()
{
    deviceCache.clear();

    auto devices = EnumeratedDevices {};

    if (auto error = enumerateDevices(devices); error != Error::NoError)
        return error;

    auto usedIds = Vector<int> {};

    for (const auto& playbackInfo: devices.playback)
    {
        auto entry = CachedDevice {};
        entry.id = idForDevice(playbackInfo.name, usedIds);
        usedIds.add(entry.id);
        entry.playbackId = playbackInfo.id;
        entry.hasPlayback = true;
        entry.info =
            buildDeviceInfo(playbackInfo, ma_device_type_playback, entry.id);
        deviceCache.add(std::move(entry));
    }

    for (const auto& captureDevice: devices.capture)
    {
        auto matched = false;

        for (auto& cached: deviceCache)
        {
            if (!cached.hasPlayback)
                continue;

            if (cached.info.name == captureDevice.name)
            {
                cached.captureId = captureDevice.id;
                cached.hasCapture = true;

                auto captureInfo = buildDeviceInfo(
                    captureDevice, ma_device_type_capture, cached.id);

                cached.info.inputChannels = captureInfo.inputChannels;
                cached.info.isDefaultInput = captureInfo.isDefaultInput;
                cached.info.duplexChannels =
                    std::min(cached.info.outputChannels, cached.info.inputChannels);

                for (auto rate: captureInfo.sampleRates)
                    cached.info.sampleRates.addIfNotThere(rate);

                cached.info.sampleRates.sort();
                matched = true;
                break;
            }
        }

        if (!matched)
        {
            auto entry = CachedDevice {};
            entry.id = idForDevice(captureDevice.name, usedIds);
            usedIds.add(entry.id);
            entry.captureId = captureDevice.id;
            entry.hasCapture = true;
            entry.info =
                buildDeviceInfo(captureDevice, ma_device_type_capture, entry.id);
            deviceCache.add(std::move(entry));
        }
    }

    resolveDefaults();

    return Error::NoError;
}

void DeviceManager::resolveDefaults()
{
    auto flagFor = [](CachedDevice& cached, bool input) -> bool&
    { return input ? cached.info.isDefaultInput : cached.info.isDefaultOutput; };

    auto resolve = [&](bool input)
    {
        auto platformName = getDefaultDeviceName(input);

        for (auto& cached: deviceCache)
        {
            if (platformName.empty() || cached.info.name != platformName)
                continue;

            if (!cached.info.hasChannels(input))
                continue;

            for (auto& other: deviceCache)
                flagFor(other, input) = false;

            flagFor(cached, input) = true;
            return;
        }

        for (auto& cached: deviceCache)
            if (flagFor(cached, input))
                return;

        for (auto& cached: deviceCache)
        {
            if (!cached.info.hasChannels(input))
                continue;

            flagFor(cached, input) = true;
            return;
        }
    };

    resolve(false);
    resolve(true);
}

Vector<DeviceInfo> DeviceManager::getDevices()
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);
    refreshDeviceCache();

    auto result = Vector<DeviceInfo> {};
    result.reserve(deviceCache.size());

    for (const auto& cached: deviceCache)
        result.add(cached.info);

    return result;
}

DeviceInfo DeviceManager::getDefaultInputDevice()
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);
    refreshDeviceCache();

    for (const auto& cached: deviceCache)
        if (cached.hasCapture && cached.info.isDefaultInput)
            return cached.info;

    for (const auto& cached: deviceCache)
        if (cached.hasCapture)
            return cached.info;

    return {};
}

DeviceInfo DeviceManager::getDefaultOutputDevice()
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);
    refreshDeviceCache();

    for (const auto& cached: deviceCache)
        if (cached.hasPlayback && cached.info.isDefaultOutput)
            return cached.info;

    for (const auto& cached: deviceCache)
        if (cached.hasPlayback)
            return cached.info;

    return {};
}

Vector<EndpointInfo> DeviceManager::getEndpoints()
{
    auto result = Vector<EndpointInfo> {};
    readEndpoints(result);

    return result;
}

Error DeviceManager::readEndpoints(Vector<EndpointInfo>& result)
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    auto devices = EnumeratedDevices {};
    auto error = enumerateDevices(devices);

    result.clear();
    result.reserve(endpoints.size());

    for (const auto& endpoint: endpoints)
        result.add(endpoint.info);

    return error;
}

EndpointFormat DeviceManager::getEndpointFormat(const EndpointId& endpoint)
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    const auto* found = findEndpoint(endpoint);

    if (found == nullptr)
        return {};

    return queryEndpointFormat(&found->deviceId, endpoint.input);
}

EndpointFormat DeviceManager::getDefaultEndpointFormat(bool input)
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    return queryEndpointFormat(nullptr, input);
}

EndpointFormat DeviceManager::queryEndpointFormat(const ma_device_id* id, bool input)
{
    if (!contextInitialised)
        return {};

    if (auto native = getNativeFormat(input))
        return {.sampleRate = native->sampleRate,
                .channels = native->channels,
                .sampleRates = native->sampleRates};

    auto type = input ? ma_device_type_capture : ma_device_type_playback;
    auto info = ma_device_info {};

    if (ma_context_get_device_info(&context, type, id, &info) != MA_SUCCESS)
        return {};

    auto format = collectEndpointFormat(info);

    auto endpoint = EndpointId {.backend = currentBackend,
                                .input = input,
                                .value = getEndpointValue(context.backend, info.id)};

    if (auto current = getCurrentSampleRate(endpoint); current > 0)
        format.sampleRate = current;

    return format;
}

const Endpoint* DeviceManager::findEndpoint(const EndpointId& id)
{
    if (!id.isValid())
        return nullptr;

    auto find = [&]() -> const Endpoint*
    {
        for (const auto& endpoint: endpoints)
            if (endpoint.info.id == id)
                return &endpoint;

        return nullptr;
    };

    if (const auto* known = find())
        return known;

    auto devices = EnumeratedDevices {};
    enumerateDevices(devices);

    return find();
}

Error DeviceManager::chooseDevice(StreamParameters& params,
                                  bool input,
                                  std::optional<ma_device_id>& chosen)
{
    if (params.selection == DeviceSelection::SystemDefault)
    {
        params.device.name = getDefaultDeviceName(input);

        if (reportsLoss)
            chosen = findDefaultDeviceId(input);

        return Error::NoError;
    }

    if (params.selection == DeviceSelection::Endpoint)
    {
        if (params.endpoint.input != input)
            return Error::INVALID_PARAMETER;

        const auto* endpoint = findEndpoint(params.endpoint);

        if (endpoint == nullptr)
            return Error::NO_DEVICES_FOUND;

        params.device.name = endpoint->info.name;
        chosen = endpoint->deviceId;
        return Error::NoError;
    }

    if (deviceCache.empty())
        refreshDeviceCache();

    for (const auto& cached: deviceCache)
    {
        if (cached.id != params.device.id)
            continue;

        if (input ? cached.hasCapture : cached.hasPlayback)
        {
            chosen = input ? cached.captureId : cached.playbackId;
            break;
        }
    }

    if (reportsLoss && !chosen)
        return Error::NO_DEVICES_FOUND;

    return Error::NoError;
}

std::optional<ma_device_id> DeviceManager::findDefaultDeviceId(bool input)
{
    auto devices = EnumeratedDevices {};
    enumerateDevices(devices);

    for (const auto& endpoint: endpoints)
        if (endpoint.info.isDefault && endpoint.info.id.input == input
            && endpoint.info.id.isValid())
            return endpoint.deviceId;

    return std::nullopt;
}

const ma_device_id* DeviceManager::findDeviceId(int makeASoundId) const
{
    for (const auto& cached: deviceCache)
        if (cached.id == makeASoundId)
            return cached.hasPlayback ? &cached.playbackId : &cached.captureId;

    return nullptr;
}

Error DeviceManager::start(const StreamConfig& configToUse)
{
    if (isInsideLossCallback())
        return Error::INVALID_USE;

    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    stopLocked();

    config = configToUse;
    reportsLoss = config.lossPolicy == DeviceLossPolicy::StopAndReport;
    deviceLost = false;

    shouldRun = true;
    ensureRecoveryThread();

    auto error = openStreamLocked({.mayAskUser = true});

    if (error == Error::NoError)
        error = startLocked();

    if (error == Error::NoError)
        interrupted = false;

    auto namesADevice = config.input.has_value() || config.output.has_value();

    if (error != Error::NoError && recoversByItself() && namesADevice)
        requestRecovery();

    return error;
}

Error DeviceManager::startLocked()
{
    if (!deviceInitialised)
        return setError(Error::INVALID_DEVICE);

    lastCallbackUs = 0;

    auto result = ma_device_start(&device);

    if (result != MA_SUCCESS)
        return setError(getError(result));

    streamRunning = true;
    return setError(Error::NoError);
}

bool DeviceManager::isRunning() const
{
    return streamRunning.load() && !deviceLost.load();
}

Error DeviceManager::getLastError() const
{
    return deviceLost ? Error::DEVICE_DISCONNECT : lastError.load();
}

void DeviceManager::stop()
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    shouldRun = false;
    stopLocked();
}

void DeviceManager::stopLocked()
{
    streamRunning = false;

    if (!deviceInitialised)
        return;

    stopping = true;

    if (ma_device_is_started(&device))
        ma_device_stop(&device);

    deviceInitialised = false;
    ma_device_uninit(&device);
    stopping = false;

    releaseSession();
}

Error DeviceManager::openStreamLocked(SessionRequest request)
{
    if (!contextInitialised)
        return setError(Error::SYSTEM_ERROR);

    if (!config.input.has_value() && !config.output.has_value())
        return setError(Error::NO_DEVICES_FOUND);

    auto playbackId = std::optional<ma_device_id> {};
    auto captureId = std::optional<ma_device_id> {};

    if (config.output.has_value())
        if (auto error = chooseDevice(*config.output, false, playbackId);
            error != Error::NoError)
            return setError(error);

    if (config.input.has_value())
        if (auto error = chooseDevice(*config.input, true, captureId);
            error != Error::NoError)
            return setError(error);

    auto nativePlayback =
        config.output.has_value() ? config.output->device.outputChannels : 0;
    auto nativeCapture =
        config.input.has_value() ? config.input->device.inputChannels : 0;

    auto session = sessionConfig;

    if (session.preferredSampleRate == 0)
        session.preferredSampleRate = config.sampleRate;

    if (session.preferredBlockSize == 0)
        session.preferredBlockSize = config.maxBlockSize;

    request.wantsInput = config.input.has_value();

    if (auto sessionError = applySessionConfig(session, request);
        sessionError != Error::NoError)
        return setError(sessionError);

    auto deviceConfig = makeDeviceConfig(config,
                                         playbackId ? &*playbackId : nullptr,
                                         captureId ? &*captureId : nullptr,
                                         nativePlayback,
                                         nativeCapture);
    deviceConfig.dataCallback = audioCallback;
    deviceConfig.notificationCallback = deviceNotificationCallback;
    deviceConfig.pUserData = this;

    if (context.backend == ma_backend_custom && customBackendCallsBackPerPeriod())
        deviceConfig.noFixedSizedCallback = MA_TRUE;

    auto result = ma_device_init(&context, &deviceConfig, &device);

    if (result != MA_SUCCESS)
        return setError(getError(result));

    deviceInitialised = true;
    holdSession();
    framesElapsed = 0;

    config.maxBlockSize =
        static_cast<int>(std::max(device.playback.intermediaryBufferCap,
                                  device.capture.intermediaryBufferCap));

    if (config.maxBlockSize == 0)
        config.maxBlockSize =
            static_cast<int>(std::max(device.playback.internalPeriodSizeInFrames,
                                      device.capture.internalPeriodSizeInFrames));

    if (config.maxBlockSize == 0)
        config.maxBlockSize = static_cast<int>(deviceConfig.periodSizeInFrames);

    captureChannels = static_cast<int>(device.capture.channels);
    playbackChannels = static_cast<int>(device.playback.channels);

    auto clampSlice =
        [](int available, int first, int count, int& outFirst, int& outCount)
    {
        outCount = std::clamp(count, 0, available);
        outFirst = std::clamp(first, 0, std::max(0, available - outCount));
    };

    clampSlice(captureChannels,
               config.input.has_value() ? config.input->firstChannel : 0,
               config.getInputChannels(),
               inputFirstChannel,
               inputChannelCount);

    clampSlice(playbackChannels,
               config.output.has_value() ? config.output->firstChannel : 0,
               config.getOutputChannels(),
               outputFirstChannel,
               outputChannelCount);

    inputScratch.setSize(inputChannelCount, config.maxBlockSize);
    outputScratch.setSize(outputChannelCount, config.maxBlockSize);

    routeLatencyFrames = 0;

    if (config.output.has_value())
        routeLatencyFrames = getRouteLatency(config.output->device, false);

    if (config.input.has_value())
        routeLatencyFrames = std::max(routeLatencyFrames,
                                      getRouteLatency(config.input->device, true));

    return setError(Error::NoError);
}

int DeviceManager::getStreamLatency() const
{
    if (!deviceInitialised)
        return 0;

    auto playbackLatency =
        static_cast<int>(device.playback.internalPeriodSizeInFrames)
        * static_cast<int>(device.playback.internalPeriods);
    auto captureLatency = static_cast<int>(device.capture.internalPeriodSizeInFrames)
                          * static_cast<int>(device.capture.internalPeriods);

    return std::max(playbackLatency, captureLatency) + routeLatencyFrames;
}

int DeviceManager::getStreamSampleRate() const
{
    if (!deviceInitialised)
        return 0;

    return static_cast<int>(device.sampleRate);
}

int DeviceManager::getStreamBlockSize() const
{
    if (!deviceInitialised)
        return 0;

    return config.maxBlockSize;
}

void DeviceManager::onCallback(void* output, const void* input, ma_uint32 frameCount)
{
    auto arrived = steadyNowUs();
    auto previous = lastCallbackUs.exchange(arrived);

    if (!callback)
        return;

    auto frames = static_cast<int>(frameCount);
    auto* in = static_cast<const float*>(input);
    auto* out = static_cast<float*>(output);

    auto inChannels = std::min(inputChannelCount, inputScratch.getNumChannels());
    auto outChannels = std::min(outputChannelCount, outputScratch.getNumChannels());

    auto capacity = config.maxBlockSize;

    if (inChannels > 0)
        capacity = std::min(capacity, inputScratch.getNumSamples());

    if (outChannels > 0)
        capacity = std::min(capacity, outputScratch.getNumSamples());

    auto fits = frames <= capacity;
    auto delivered = fits ? frames : std::max(capacity, 0);

    if (inChannels > 0)
    {
        if (fits && in != nullptr)
            deinterleaveSlice(
                in, inputScratch, captureChannels, inputFirstChannel, frames);
        else
            inputScratch.getSubBuffer(0, delivered).clear();
    }

    outputScratch.getSubBuffer(0, delivered).clear();

    auto info = AudioCallbackInfo {};
    info.inputChannels = inputScratch.getChannelPointers();
    info.outputChannels = outputScratch.getChannelPointers();
    info.numSamples = delivered;
    info.numInputs = inChannels;
    info.numOutputs = outChannels;
    info.sampleRate = static_cast<int>(device.sampleRate);
    info.maxBlockSize = fits ? config.maxBlockSize : frames;
    info.latency = getStreamLatency();
    info.streamTime =
        static_cast<double>(framesElapsed) / static_cast<double>(device.sampleRate);
    info.status = getCallbackStatus(previous, arrived, frames);

    if (notificationPending.exchange(false))
        info.dirty = true;

    callback(info);

    if (playbackChannels > 0 && out != nullptr)
    {
        std::fill(out, out + playbackChannels * frames, 0.0f);

        if (fits && outChannels > 0)
            interleaveSlice(
                outputScratch, out, playbackChannels, outputFirstChannel, frames);
    }

    framesElapsed += frameCount;
}

AudioCallbackStatus DeviceManager::getCallbackStatus(std::int64_t previousUs,
                                                     std::int64_t arrivedUs,
                                                     int frames) const
{
    auto rate = static_cast<std::int64_t>(device.sampleRate);

    if (previousUs <= 0 || rate <= 0 || frames <= 0)
        return AudioCallbackStatus::OK;

    auto period = frames * std::int64_t {1000000} / rate;

    if (arrivedUs - previousUs <= period * 2 + kDropoutMarginUs)
        return AudioCallbackStatus::OK;

    return playbackChannels > 0 ? AudioCallbackStatus::OutputUnderflow
                                : AudioCallbackStatus::InputOverflow;
}

void DeviceManager::setNotificationCallback(const NotificationCallback& cb)
{
    auto replacement = std::shared_ptr<const NotificationCallback> {};

    if (cb)
        replacement = std::make_shared<const NotificationCallback>(cb);

    {
        auto lock = eacp::Threads::ScopedLock(notificationMutex);
        notificationCallback.swap(replacement);
    }
}

void DeviceManager::notifyHost(DeviceNotification notification)
{
    notificationPending = true;

    auto hostCallback = std::shared_ptr<const NotificationCallback> {};

    {
        auto lock = eacp::Threads::ScopedLock(notificationMutex);

        if (pendingNotifications.size() < kMaxPendingNotifications)
            pendingNotifications.add(notification);

        hostCallback = notificationCallback;
    }

    if (!hostCallback)
        return;

    if (notification == DeviceNotification::DeviceLost)
    {
        auto scope = LossCallbackScope(this);
        (*hostCallback)(notification);
        return;
    }

    (*hostCallback)(notification);
}

bool DeviceManager::isInsideLossCallback() const noexcept
{
    return managerReportingLoss == this;
}

Vector<DeviceNotification> DeviceManager::takeNotifications()
{
    auto lock = eacp::Threads::ScopedLock(notificationMutex);

    auto taken = pendingNotifications;
    pendingNotifications.clear();

    return taken;
}

void DeviceManager::onNotification(ma_device_notification_type type)
{
    if (stopping)
        return;

    if (type == ma_device_notification_type_interruption_began
        || type == ma_device_notification_type_interruption_ended)
        return;

    if (type == ma_device_notification_type_stopped)
        streamRunning = false;

    if (type == ma_device_notification_type_stopped && interrupted)
        return;

    if (type == ma_device_notification_type_stopped && reportsLoss)
    {
        reportLoss();
        return;
    }

    notifyHost(getNotification(type));

    if (type == ma_device_notification_type_stopped && autoRecover)
        requestRecovery();
}

bool DeviceManager::recoversByItself() const
{
    return autoRecover && !reportsLoss;
}

void DeviceManager::reportLoss()
{
    if (!shouldRun || deviceLost.exchange(true))
        return;

    notifyHost(DeviceNotification::DeviceLost);

    {
        auto lock = eacp::Threads::ScopedLock(recoveryMutex);
        lossRequested = true;
    }

    recoveryCv.notifyOne();
}

void DeviceManager::closeLostStream()
{
    auto starved = false;

    {
        auto lock = eacp::Threads::ScopedLock(deviceMutex);

        auto silent = reportsLoss && isStarved();

        if (silent && silentAtLastCheck)
            starved = !deviceLost.exchange(true);

        silentAtLastCheck = silent;

        if (deviceLost)
            stopLocked();
    }

    if (starved)
        notifyHost(DeviceNotification::DeviceLost);
}

void DeviceManager::onInterruption(bool began, bool shouldResume)
{
    auto owned = shouldRun.load();

    if (began)
    {
        interrupted = true;
        streamRunning = false;

        if (owned)
            notifyHost(DeviceNotification::InterruptionBegan);

        return;
    }

    interrupted = false;

    if (!owned)
        return;

    notifyHost(shouldResume ? DeviceNotification::InterruptionEndedShouldResume
                            : DeviceNotification::InterruptionEnded);

    if (shouldResume && recoversByItself())
        requestRecovery();
}

bool DeviceManager::isStarved() const
{
    auto watched = autoRecover || reportsLoss;

    if (!shouldRun || !watched || interrupted || !streamRunning)
        return false;

    auto last = lastCallbackUs.load();

    return last > 0 && steadyNowUs() - last > kStarvationTimeoutUs;
}

void DeviceManager::ensureRecoveryThread()
{
    if (eacp::Platform::isWeb() || !eacp::Platform::hasThreads()
        || recoveryThread.isJoinable())
        return;

    recoveryThread.start([this] { runRecovery(); });
}

void DeviceManager::requestRecovery()
{
    {
        auto lock = eacp::Threads::ScopedLock(recoveryMutex);
        recoveryRequested = true;
    }

    recoveryCv.notifyOne();
}

void DeviceManager::runRecovery()
{
    auto lock = eacp::Threads::ScopedLock(recoveryMutex);

    while (true)
    {
        recoveryCv.waitFor(
            lock,
            kWatchdogInterval,
            [this] { return recoveryRequested || lossRequested || recoveryQuit; });

        if (recoveryQuit)
            return;

        lossRequested = false;

        if (reportsLoss)
        {
            lock.unlock();
            closeLostStream();
            lock.lock();
        }

        auto starved = !recoveryRequested && !reportsLoss && isStarved();

        if (!recoveryRequested && !starved)
            continue;

        recoveryRequested = false;

        if (starved)
        {
            streamRunning = false;

            lock.unlock();
            notifyHost(DeviceNotification::Stopped);
            lock.lock();
        }

        while (!recoveryQuit)
        {
            lock.unlock();
            auto recovered = tryReopen();
            lock.lock();

            if (recovered)
                break;

            recoveryCv.waitFor(
                lock, kRecoveryRetryInterval, [this] { return recoveryQuit; });
        }
    }
}

bool DeviceManager::tryReopen()
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    if (!shouldRun || interrupted || reportsLoss)
        return true;

    stopLocked();
    repointConfigToCache();

    if (openStreamLocked({.mayAskUser = false}) != Error::NoError)
        return false;

    return startLocked() == Error::NoError;
}

void DeviceManager::repointConfigToCache()
{
    refreshDeviceCache();

    auto repoint = [this](std::optional<StreamParameters>& params, bool input)
    {
        if (!params.has_value() || params->selection != DeviceSelection::Device)
            return;

        for (const auto& cached: deviceCache)
        {
            if (cached.info.name != params->device.name)
                continue;

            if (input ? cached.hasCapture : cached.hasPlayback)
            {
                params->device = cached.info;
                return;
            }
        }
    };

    repoint(config.input, true);
    repoint(config.output, false);
}

void audioCallback(ma_device* dev,
                   void* output,
                   const void* input,
                   ma_uint32 frameCount)
{
    auto* manager = static_cast<DeviceManager*>(dev->pUserData);

    if (manager != nullptr)
        manager->onCallback(output, input, frameCount);
}

void deviceNotificationCallback(const ma_device_notification* notification)
{
    if (notification == nullptr || notification->pDevice == nullptr)
        return;

    auto* manager = static_cast<DeviceManager*>(notification->pDevice->pUserData);

    if (manager != nullptr)
        manager->onNotification(notification->type);
}

} // namespace MakeASound::MiniAudio
