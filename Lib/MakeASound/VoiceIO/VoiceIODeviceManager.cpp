#include "VoiceIODeviceManager.h"
#include "../Devices/AudioSession.h"
#include "../Devices/DeviceQueries.h"
#include "../Devices/VoiceProcessing.h"
#include "../Common/AudioUnitProperties-Apple.h"
#include "../Common/Clock.h"

#include <eacp/Core/Utils/Time.h>

#include <algorithm>
#include <cmath>

namespace MakeASound::VoiceIO
{
namespace
{
// The most the unit is allowed to ask for in one render, and what the input render
// buffer holds. The host's callback never sees more than its own maxBlockSize: a
// render this long is cut into blocks.
constexpr auto kMaxFramesPerSlice = 4096;

// Room for the microphone to run several slices ahead of the output before frames
// are dropped. In practice the two alternate and the FIFO holds one slice.
constexpr auto kFifoCapacity = 4 * kMaxFramesPerSlice;

constexpr auto kDefaultBlockSize = 512;
constexpr auto kFallbackSampleRate = 48000;

constexpr auto kRecoveryRetryInterval = eacp::Time::MS {250};
constexpr auto kWatchdogInterval = eacp::Time::MS {250};
constexpr auto kStarvationTimeoutUs = std::int64_t {1000000};

Error toError(OSStatus status)
{
    switch (status)
    {
        case noErr:
            return Error::NoError;
        case kAudioUnitErr_FormatNotSupported:
        case kAudioUnitErr_InvalidPropertyValue:
        case kAudioUnitErr_InvalidParameter:
            return Error::INVALID_PARAMETER;
        case kAudioUnitErr_InvalidProperty:
        case kAudioUnitErr_PropertyNotWritable:
            return Error::DRIVER_ERROR;
        case kAudioUnitErr_Uninitialized:
        case kAudioUnitErr_CannotDoInCurrentContext:
            return Error::INVALID_USE;
        default:
            return Error::SYSTEM_ERROR;
    }
}

AudioStreamBasicDescription makePlanarFloat(double rate, int channels)
{
    auto format = AudioStreamBasicDescription {};
    format.mSampleRate = rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked
                          | kAudioFormatFlagIsNonInterleaved;
    format.mBytesPerPacket = sizeof(float);
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = sizeof(float);
    format.mChannelsPerFrame = static_cast<UInt32>(channels);
    format.mBitsPerChannel = 32;

    return format;
}

OSStatus setFlag(AudioUnit unit, AudioUnitPropertyID property, bool value)
{
    return setProperty(unit, property, UInt32 {value ? 1u : 0u});
}

UInt32 toDuckingLevel(OtherAudioDucking ducking)
{
    switch (ducking)
    {
        case OtherAudioDucking::Minimum:
            return 10;
        case OtherAudioDucking::Medium:
            return 20;
        case OtherAudioDucking::Maximum:
            return 30;
        case OtherAudioDucking::Default:
            break;
    }

    return 0;
}

OSStatus inputProc(void* refCon,
                   AudioUnitRenderActionFlags* flags,
                   const AudioTimeStamp* timeStamp,
                   UInt32,
                   UInt32 frames,
                   AudioBufferList*)
{
    return static_cast<DeviceManager*>(refCon)->onInput(flags, timeStamp, frames);
}

OSStatus renderProc(void* refCon,
                    AudioUnitRenderActionFlags* flags,
                    const AudioTimeStamp* timeStamp,
                    UInt32,
                    UInt32 frames,
                    AudioBufferList* output)
{
    return static_cast<DeviceManager*>(refCon)->onRender(
        flags, timeStamp, frames, output);
}

void runningListener(void* refCon,
                     AudioUnit unit,
                     AudioUnitPropertyID,
                     AudioUnitScope,
                     AudioUnitElement)
{
    static_cast<DeviceManager*>(refCon)->onUnitRunningChanged(unit);
}
} // namespace

MonoFifo::MonoFifo(int capacityToUse)
    : storage(static_cast<std::size_t>(capacityToUse), 0.0f)
    , capacity(capacityToUse)
{
}

bool MonoFifo::write(const float* source, int frames) noexcept
{
    auto written = writePosition.load(std::memory_order_relaxed);
    auto read = readPosition.load(std::memory_order_acquire);
    auto space = capacity - static_cast<int>(written - read);
    auto count = std::min(frames, space);

    for (auto i = 0; i < count; ++i)
        storage[static_cast<std::size_t>((written + i) % capacity)] = source[i];

    writePosition.store(written + count, std::memory_order_release);

    return count == frames;
}

int MonoFifo::read(float* destination, int frames) noexcept
{
    auto read = readPosition.load(std::memory_order_relaxed);
    auto written = writePosition.load(std::memory_order_acquire);
    auto count = std::min(frames, static_cast<int>(written - read));

    for (auto i = 0; i < count; ++i)
        destination[i] = storage[static_cast<std::size_t>((read + i) % capacity)];

    std::fill(destination + count, destination + frames, 0.0f);
    readPosition.store(read + count, std::memory_order_release);

    return count;
}

int MonoFifo::getAvailable() const noexcept
{
    return static_cast<int>(writePosition.load(std::memory_order_acquire)
                            - readPosition.load(std::memory_order_acquire));
}

void MonoFifo::trimTo(int frames) noexcept
{
    auto excess = getAvailable() - frames;

    if (excess > 0)
        readPosition.fetch_add(static_cast<std::uint64_t>(excess),
                               std::memory_order_acq_rel);
}

void MonoFifo::reset() noexcept
{
    readPosition.store(writePosition.load());
}

DeviceManager::DeviceManager()
    : fifo(kFifoCapacity)
    , inputRender(static_cast<std::size_t>(kMaxFramesPerSlice), 0.0f)
{
}

DeviceManager::~DeviceManager()
{
    {
        auto lock = eacp::Threads::ScopedLock(recoveryMutex);
        recoveryQuit = true;
    }

    recoveryCv.notifyAll();
    recoveryThread.join();

    stop();
}

Error DeviceManager::setError(Error error)
{
    lastError = error;
    return error;
}

Error DeviceManager::start(const StreamConfig& configToUse)
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    closeLocked();

    config = configToUse;
    shouldRun = true;
    interrupted = false;
    ensureRecoveryThread();

    auto error = openLocked();

    // Retrying cannot conjure a missing unit or make a refused format acceptable.
    auto worthRetrying = error != Error::NOT_SUPPORTED
                         && error != Error::INVALID_PARAMETER
                         && error != Error::NO_DEVICES_FOUND;

    if (error != Error::NoError && autoRecover && worthRetrying)
        requestRecovery();

    return error;
}

void DeviceManager::stop()
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    shouldRun = false;
    closeLocked();
}

bool DeviceManager::isRunning() const
{
    return streamRunning.load();
}

Error DeviceManager::getLastError() const
{
    return lastError.load();
}

int DeviceManager::getStreamLatency() const
{
    return streamRunning ? latencyFrames : 0;
}

int DeviceManager::getStreamSampleRate() const
{
    return streamRunning ? sampleRate : 0;
}

int DeviceManager::getStreamBlockSize() const
{
    return streamRunning ? blockSize : 0;
}

Error DeviceManager::setOptions(const VoiceProcessingOptions& options)
{
    auto lock = eacp::Threads::ScopedLock(deviceMutex);

    config.voiceProcessing = options;
    config.voiceProcessing.enabled = true;

    if (unit == nullptr)
        return Error::INVALID_USE;

    return applyOptionsLocked(config.voiceProcessing);
}

int DeviceManager::resolveSampleRateLocked() const
{
    if (config.sampleRate > 0)
        return config.sampleRate;

    auto hardware = AudioStreamBasicDescription {};
    auto status = getProperty(
        unit, kAudioUnitProperty_StreamFormat, hardware, kAudioUnitScope_Output);

    if (status == noErr && hardware.mSampleRate > 0.0)
        return static_cast<int>(std::lround(hardware.mSampleRate));

    return kFallbackSampleRate;
}

Error DeviceManager::configureUnitLocked(int rate)
{
    auto input = makePlanarFloat(rate, 1);

    auto status = setProperty(
        unit, kAudioUnitProperty_StreamFormat, input, kAudioUnitScope_Output, 1);

    if (status != noErr)
        return toError(status);

    // The unit's output is mono on some platforms; a stereo request falls back to
    // one channel rather than failing the open.
    auto setOutputFormat = [this, rate](int channels)
    {
        return setProperty(unit,
                           kAudioUnitProperty_StreamFormat,
                           makePlanarFloat(rate, channels),
                           kAudioUnitScope_Input);
    };

    status = setOutputFormat(unitOutputChannels);

    if (status != noErr && unitOutputChannels > 1)
    {
        unitOutputChannels = 1;
        outputChannels = std::min(outputChannels, 1);
        status = setOutputFormat(unitOutputChannels);
    }

    if (status != noErr)
        return toError(status);

    setProperty(unit,
                kAudioUnitProperty_MaximumFramesPerSlice,
                static_cast<UInt32>(kMaxFramesPerSlice));

    status = setProperty(unit,
                         kAudioOutputUnitProperty_SetInputCallback,
                         AURenderCallbackStruct {inputProc, this},
                         kAudioUnitScope_Global,
                         1);

    if (status != noErr)
        return toError(status);

    status = setProperty(unit,
                         kAudioUnitProperty_SetRenderCallback,
                         AURenderCallbackStruct {renderProc, this},
                         kAudioUnitScope_Input);

    return toError(status);
}

Error DeviceManager::applyOptionsLocked(const VoiceProcessingOptions& options)
{
    auto status =
        setFlag(unit, kAUVoiceIOProperty_BypassVoiceProcessing, options.bypass);

    if (status == noErr)
        status = setFlag(unit,
                         kAUVoiceIOProperty_VoiceProcessingEnableAGC,
                         options.automaticGainControl);

    if (status == noErr)
        status = setFlag(unit, kAUVoiceIOProperty_MuteOutput, options.muteOutput);

    // Newer than the deployment targets; older systems duck at their own level.
    if (__builtin_available(macOS 14.0, iOS 17.0, *))
    {
        auto ducking = AUVoiceIOOtherAudioDuckingConfiguration {};
        ducking.mEnableAdvancedDucking = false;
        ducking.mDuckingLevel = static_cast<AUVoiceIOOtherAudioDuckingLevel>(
            toDuckingLevel(options.ducking));

        setProperty(
            unit, kAUVoiceIOProperty_OtherAudioDuckingConfiguration, ducking);
    }

    return setError(toError(status));
}

Error DeviceManager::openLocked()
{
    if (!config.input.has_value())
        return setError(Error::NO_DEVICES_FOUND);

    // The session first, as the miniaudio backend does: on iOS the unit takes its
    // route from it. Following the stream where the app has not said otherwise.
    auto session = makeVoiceSessionConfig(sessionConfig);

    if (session.preferredSampleRate == 0)
        session.preferredSampleRate = config.sampleRate;

    if (session.preferredBlockSize == 0)
        session.preferredBlockSize = config.maxBlockSize;

    if (auto error =
            applySessionConfig(session, {.wantsInput = true, .mayAskUser = true});
        error != Error::NoError)
        return setError(error);

    auto description = AudioComponentDescription {};
    description.componentType = kAudioUnitType_Output;
    description.componentSubType = kAudioUnitSubType_VoiceProcessingIO;
    description.componentManufacturer = kAudioUnitManufacturer_Apple;

    auto* component = AudioComponentFindNext(nullptr, &description);

    if (component == nullptr)
        return setError(Error::NOT_SUPPORTED);

    if (auto status = AudioComponentInstanceNew(component, &unit); status != noErr)
    {
        unit = nullptr;
        return setError(toError(status));
    }

    // Released by closeLocked, which every unit reaches.
    holdSession();

    auto fail = [this](OSStatus status)
    {
        closeLocked();
        return setError(toError(status));
    };

    auto enable = UInt32 {1};
    auto status = setProperty(
        unit, kAudioOutputUnitProperty_EnableIO, enable, kAudioUnitScope_Input, 1);

    if (status == noErr)
        status = setProperty(
            unit, kAudioOutputUnitProperty_EnableIO, enable, kAudioUnitScope_Output);

    if (status != noErr)
        return fail(status);

    selectDevices(unit, config);

    outputChannels =
        config.output.has_value() ? std::clamp(config.getOutputChannels(), 1, 2) : 0;
    unitOutputChannels = std::max(outputChannels, 1);
    sampleRate = resolveSampleRateLocked();
    blockSize = config.maxBlockSize > 0 ? config.maxBlockSize : kDefaultBlockSize;
    blockSize = std::min(blockSize, kMaxFramesPerSlice);

    if (auto error = configureUnitLocked(sampleRate); error != Error::NoError)
    {
        closeLocked();
        return setError(error);
    }

    if (status = AudioUnitInitialize(unit); status != noErr)
        return fail(status);

    if (auto error = applyOptionsLocked(config.voiceProcessing);
        error != Error::NoError)
    {
        closeLocked();
        return setError(error);
    }

    inputScratch.setSize(1, blockSize);
    outputScratch.setSize(outputChannels, blockSize);
    fifo.reset();
    framesElapsed = 0;
    overflowed = false;

    auto unitLatency = Float64 {};
    getProperty(unit, kAudioUnitProperty_Latency, unitLatency);

    auto routeLatency = getRouteLatency(config.input->device, true);

    if (config.output.has_value())
        routeLatency =
            std::max(routeLatency, getRouteLatency(config.output->device, false));

    latencyFrames =
        blockSize + static_cast<int>(unitLatency * sampleRate) + routeLatency;

    AudioUnitAddPropertyListener(
        unit, kAudioOutputUnitProperty_IsRunning, runningListener, this);

    watcher = watchPlatform(config,
                            [this](PlatformEvent event) { onPlatformEvent(event); });

    lastCallbackUs = 0;

    if (status = AudioOutputUnitStart(unit); status != noErr)
        return fail(status);

    streamRunning = true;
    return setError(Error::NoError);
}

void DeviceManager::closeLocked()
{
    streamRunning = false;

    if (unit == nullptr)
        return;

    // Our own teardown stops the unit, which its listener would report.
    stopping = true;

    watcher = {};

    AudioUnitRemovePropertyListenerWithUserData(
        unit, kAudioOutputUnitProperty_IsRunning, runningListener, this);

    AudioOutputUnitStop(unit);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    unit = nullptr;

    stopping = false;

    // Deactivates only if no other stream still holds the session.
    releaseSession();
}

OSStatus DeviceManager::onInput(AudioUnitRenderActionFlags* flags,
                                const AudioTimeStamp* timeStamp,
                                UInt32 frames)
{
    auto count = static_cast<int>(frames);

    if (count > static_cast<int>(inputRender.size()))
    {
        overflowed = true;
        return noErr;
    }

    auto list = AudioBufferList {};
    list.mNumberBuffers = 1;
    list.mBuffers[0].mNumberChannels = 1;
    list.mBuffers[0].mDataByteSize = frames * sizeof(float);
    list.mBuffers[0].mData = inputRender.data();

    auto status = AudioUnitRender(unit, flags, timeStamp, 1, frames, &list);

    // A microphone the app may not use renders an error; the render side pads
    // with silence, so the output keeps running either way.
    if (status != noErr)
        return status;

    if (!fifo.write(inputRender.data(), count))
        overflowed = true;

    return noErr;
}

OSStatus DeviceManager::onRender(AudioUnitRenderActionFlags*,
                                 const AudioTimeStamp*,
                                 UInt32 frames,
                                 AudioBufferList* output)
{
    lastCallbackUs = steadyNowUs();

    auto total = static_cast<int>(frames);

    // A microphone that ran ahead (a slow start, a hiccup on the output side) is
    // caught up here, so the input never lags the output by more than a slice.
    if (fifo.getAvailable() > total * 2 + blockSize)
        fifo.trimTo(total);

    auto buffers = output != nullptr ? static_cast<int>(output->mNumberBuffers) : 0;
    auto done = 0;

    while (done < total)
    {
        auto count = std::min(total - done, blockSize);

        fifo.read(inputScratch.getChannelPointer(0), count);
        outputScratch.getSubBuffer(0, count).clear();

        auto info = AudioCallbackInfo {};
        info.inputChannels = inputScratch.getChannelPointers();
        info.outputChannels = outputScratch.getChannelPointers();
        info.numInputs = 1;
        info.numOutputs = outputChannels;
        info.numSamples = count;
        info.sampleRate = sampleRate;
        info.maxBlockSize = blockSize;
        info.latency = latencyFrames;
        info.streamTime =
            static_cast<double>(framesElapsed) / static_cast<double>(sampleRate);
        info.status = overflowed.exchange(false) ? AudioCallbackStatus::InputOverflow
                                                 : AudioCallbackStatus::OK;

        if (notificationPending.exchange(false))
            info.dirty = true;

        if (callback)
            callback(info);

        for (auto channel = 0; channel < buffers; ++channel)
        {
            auto& buffer = output->mBuffers[channel];
            auto capacity = static_cast<int>(buffer.mDataByteSize / sizeof(float));

            if (buffer.mData == nullptr || capacity < done + count)
                continue;

            auto* destination = static_cast<float*>(buffer.mData) + done;

            if (channel < outputChannels)
            {
                const auto* source = outputScratch.getChannelPointer(channel);
                std::copy(source, source + count, destination);
            }
            else
            {
                std::fill(destination, destination + count, 0.0f);
            }
        }

        done += count;
        framesElapsed += static_cast<std::uint64_t>(count);
    }

    return noErr;
}

void DeviceManager::report(DeviceNotification notification)
{
    notificationPending = true;
    notify(notification);
}

void DeviceManager::onUnitRunningChanged(AudioUnit changedUnit)
{
    if (stopping)
        return;

    auto running = UInt32 {};

    if (getProperty(changedUnit, kAudioOutputUnitProperty_IsRunning, running)
        != noErr)
        return;

    if (running != 0 || !streamRunning.exchange(false))
        return;

    // An interruption stops the unit too; its own events tell that story.
    if (interrupted)
        return;

    report(DeviceNotification::Stopped);

    if (autoRecover)
        requestRecovery();
}

void DeviceManager::onPlatformEvent(PlatformEvent event)
{
    if (stopping)
        return;

    switch (event)
    {
        case PlatformEvent::Rerouted:
            report(DeviceNotification::Rerouted);
            return;

        case PlatformEvent::ReroutedNeedsReopen:
            report(DeviceNotification::Rerouted);
            break;

        case PlatformEvent::DeviceLost:
        case PlatformEvent::ServicesReset:
            streamRunning = false;
            report(DeviceNotification::Stopped);
            break;

        case PlatformEvent::InterruptionBegan:
            interrupted = true;
            streamRunning = false;
            report(DeviceNotification::InterruptionBegan);
            return;

        // Without ShouldResume the system did not ask for playback back: the
        // host's call.
        case PlatformEvent::InterruptionEnded:
            interrupted = false;
            report(DeviceNotification::InterruptionEnded);
            return;

        case PlatformEvent::InterruptionEndedShouldResume:
            interrupted = false;
            report(DeviceNotification::InterruptionEndedShouldResume);
            break;
    }

    if (autoRecover && shouldRun)
        requestRecovery();
}

bool DeviceManager::isStarved() const
{
    // A stream already known to be down is recovery's or the host's to restart.
    if (!shouldRun || !autoRecover || interrupted || !streamRunning)
        return false;

    auto last = lastCallbackUs.load();
    return last > 0 && steadyNowUs() - last > kStarvationTimeoutUs;
}

void DeviceManager::ensureRecoveryThread()
{
    if (recoveryThread.isJoinable())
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
        recoveryCv.waitFor(lock,
                           kWatchdogInterval,
                           [this] { return recoveryRequested || recoveryQuit; });

        if (recoveryQuit)
            return;

        auto starved = !recoveryRequested && isStarved();

        if (!recoveryRequested && !starved)
            continue;

        recoveryRequested = false;

        if (starved)
        {
            streamRunning = false;

            lock.unlock();
            report(DeviceNotification::Stopped);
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
    {
        auto lock = eacp::Threads::ScopedLock(deviceMutex);

        // The host stopped the stream, or an interruption holds the session; the
        // end of the interruption asks again.
        if (!shouldRun || interrupted)
            return true;

        closeLocked();

        if (openLocked() != Error::NoError)
            return false;
    }

    // Outside the lock: the host may call straight back into the manager.
    report(DeviceNotification::Started);
    return true;
}

} // namespace MakeASound::VoiceIO
