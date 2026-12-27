#include "DriverStream.h"
#include "SampleConversion.h"

#include "../Common/Clock.h"
#include "../Devices/CallbackTiming.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace MakeASound::ASIO
{
namespace
{
constexpr auto asioVersion = 2L;

std::atomic<DriverStream*> claimedStream {nullptr};
std::atomic<int> numCallbacksInside {0};

void waitForCallbacksToLeave() noexcept
{
    while (numCallbacksInside > 0)
        Sleep(1);
}

ChannelRange clampTo(int available, const ChannelRange& wanted) noexcept
{
    auto count = std::clamp(wanted.count, 0, available);
    return {.first = std::clamp(wanted.first, 0, available - count), .count = count};
}

void addBufferInfos(const ChannelRange& range,
                    bool input,
                    Vector<ASIOBufferInfo>& infos)
{
    for (auto channel = 0; channel < range.count; ++channel)
    {
        auto info = ASIOBufferInfo {};
        info.isInput = input ? ASIOTrue : ASIOFalse;
        info.channelNum = range.first + channel;
        infos.add(info);
    }
}

bool isAnswered(long selector) noexcept
{
    switch (selector)
    {
        case kAsioSelectorSupported:
        case kAsioEngineVersion:
        case kAsioResetRequest:
        case kAsioBufferSizeChange:
        case kAsioResyncRequest:
        case kAsioLatenciesChanged:
        case kAsioSupportsTimeInfo:
        case kAsioOverload:
            return true;

        default:
            return false;
    }
}
} // namespace

// Entered before the claimed stream is read, so that whoever stops the stream
// sees either the callback inside or the callback sees it stopped.
class DriverStream::ScopedCallback
{
public:
    ScopedCallback() noexcept
    {
        ++numCallbacksInside;
        stream = claimedStream;
    }

    ~ScopedCallback() { --numCallbacksInside; }

    ScopedCallback(const ScopedCallback&) = delete;
    ScopedCallback& operator=(const ScopedCallback&) = delete;

    DriverStream* stream = nullptr;
};

ASIOCallbacks DriverStream::callbacks = {.bufferSwitch = bufferSwitch,
                                         .sampleRateDidChange = sampleRateDidChange,
                                         .asioMessage = asioMessage,
                                         .bufferSwitchTimeInfo =
                                             bufferSwitchTimeInfo};

void DriverRequests::clear() noexcept
{
    reset = false;
    latenciesChanged = false;
    bufferSizeChange = false;
    sampleRateChange = false;
    blockSize = 0;
}

bool DriverRequests::any() const noexcept
{
    return reset || latenciesChanged || bufferSizeChange || sampleRateChange;
}

DriverStream::DriverStream(const Callback& callbackToUse) noexcept
    : callback(callbackToUse)
{
}

DriverStream::~DriverStream()
{
    release();
}

bool DriverStream::claim() noexcept
{
    auto* unclaimed = static_cast<DriverStream*>(nullptr);
    return claimedStream.compare_exchange_strong(unclaimed, this);
}

void DriverStream::release() noexcept
{
    auto* self = this;

    if (claimedStream.compare_exchange_strong(self, nullptr))
        waitForCallbacksToLeave();
}

Error DriverStream::open(IASIO& driver,
                         const DriverCapabilities& capabilities,
                         const StreamRequest& request)
{
    requests.clear();
    overloaded = false;

    if (auto error = openSampleRate(driver, request.sampleRate);
        error != Error::NoError)
        return error;

    if (auto error = openBlockSize(driver, request.blockSize);
        error != Error::NoError)
        return error;

    if (auto error = openBuffers(driver, capabilities, request);
        error != Error::NoError)
        return error;

    readLatency(driver);
    outputReadyDriver = driver.outputReady() == ASE_OK ? &driver : nullptr;

    return Error::NoError;
}

Error DriverStream::openSampleRate(IASIO& driver, int requested)
{
    auto readRate = [&]
    { return static_cast<int>(std::lround(readCurrentSampleRate(driver))); };

    auto current = readRate();

    if (requested > 0 && requested != current)
    {
        if (driver.setSampleRate(requested) != ASE_OK)
            return Error::INVALID_PARAMETER;

        current = readRate();

        if (current <= 0)
            current = requested;
    }

    sampleRate = current;
    return current > 0 ? Error::NoError : Error::DRIVER_ERROR;
}

Error DriverStream::openBlockSize(IASIO& driver, int requested)
{
    auto sizes = BufferSizes {};

    if (auto result = readBufferSizes(driver, sizes); result != ASE_OK)
        return getError(result);

    blockSize = getNearestBlockSize(sizes, requested);
    return blockSize > 0 ? Error::NoError : Error::DRIVER_ERROR;
}

Error DriverStream::openBuffers(IASIO& driver,
                                const DriverCapabilities& capabilities,
                                const StreamRequest& request)
{
    auto inputRange = clampTo(capabilities.inputs.size(), request.inputs);
    auto outputRange = clampTo(capabilities.outputs.size(), request.outputs);
    auto numChannels = inputRange.count + outputRange.count;

    if (numChannels == 0)
        return Error::INVALID_PARAMETER;

    auto infos = Vector<ASIOBufferInfo> {};
    addBufferInfos(inputRange, true, infos);
    addBufferInfos(outputRange, false, infos);

    inputs.clear();
    outputs.clear();

    for (auto& info: infos)
    {
        auto isInput = info.isInput == ASIOTrue;
        auto& described = isInput ? capabilities.inputs : capabilities.outputs;
        auto type = described[static_cast<int>(info.channelNum)].sampleType;

        if (!isSupported(type))
            return Error::NOT_SUPPORTED;

        (isInput ? inputs : outputs).add(Channel {.sampleType = type});
    }

    inputScratch.setSize(inputs.size(), blockSize);
    outputScratch.setSize(outputs.size(), blockSize);

    if (auto result =
            driver.createBuffers(infos.data(), numChannels, blockSize, &callbacks);
        result != ASE_OK)
        return getError(result);

    hasBuffers = true;

    for (auto index = 0; index < numChannels; ++index)
    {
        auto isInput = index < inputs.size();
        auto& channel = isInput ? inputs[index] : outputs[index - inputs.size()];

        for (auto half = 0; half < 2; ++half)
        {
            auto* buffer = infos[index].buffers[half];

            if (buffer == nullptr)
                return Error::DRIVER_ERROR;

            channel.halves[half] = buffer;

            if (!isInput)
                std::memset(buffer,
                            0,
                            static_cast<std::size_t>(blockSize)
                                * static_cast<std::size_t>(
                                    getBytesPerSample(channel.sampleType)));
        }
    }

    return Error::NoError;
}

void DriverStream::readLatency(IASIO& driver) noexcept
{
    auto input = 0L;
    auto output = 0L;

    if (driver.getLatencies(&input, &output) != ASE_OK)
    {
        latency = blockSize.load();
        return;
    }

    latency = static_cast<int>(
        std::max(inputs.empty() ? 0L : input, outputs.empty() ? 0L : output));
}

Error DriverStream::start(IASIO& driver)
{
    lastCallbackUs = 0;
    framesElapsed = 0;
    processing = true;

    auto result = driver.start();
    started = result == ASE_OK;

    return getError(result);
}

void DriverStream::close(IASIO& driver) noexcept
{
    if (started)
        driver.stop();

    started = false;
    processing = false;
    waitForCallbacksToLeave();

    outputReadyDriver = nullptr;

    if (hasBuffers)
        driver.disposeBuffers();

    hasBuffers = false;
    sampleRate = 0;
    blockSize = 0;
    latency = 0;
}

void DriverStream::process(int half) noexcept
{
    auto arrivedUs = steadyNowUs();
    auto numSamples = blockSize.load();
    auto rate = sampleRate.load();

    for (auto channel = 0; channel < inputs.size(); ++channel)
        toFloat(inputs[channel].sampleType,
                inputs[channel].halves[half],
                inputScratch.getChannelPointer(channel),
                numSamples);

    outputScratch.clear();

    auto info = AudioCallbackInfo {};
    info.numInputs = inputs.size();
    info.numOutputs = outputs.size();
    info.inputChannels = inputScratch.getChannelPointers();
    info.outputChannels = outputScratch.getChannelPointers();
    info.numSamples = numSamples;
    info.maxBlockSize = numSamples;
    info.sampleRate = rate;
    info.latency = latency;
    info.streamTime = static_cast<double>(framesElapsed) / rate;
    info.dirty = dirty.exchange(false);

    auto dropped = overloaded.exchange(false)
                   || isDropout(lastCallbackUs, arrivedUs, numSamples, rate);

    if (dropped)
        info.status = outputs.empty() ? AudioCallbackStatus::InputOverflow
                                      : AudioCallbackStatus::OutputUnderflow;

    lastCallbackUs = arrivedUs;

    if (callback)
        callback(info);

    for (auto channel = 0; channel < outputs.size(); ++channel)
        fromFloat(outputs[channel].sampleType,
                  outputScratch.getChannelPointer(channel),
                  outputs[channel].halves[half],
                  numSamples);

    if (outputReadyDriver != nullptr)
        outputReadyDriver->outputReady();

    framesElapsed += numSamples;
}

long DriverStream::answer(long selector, long value) noexcept
{
    switch (selector)
    {
        case kAsioSelectorSupported:
            return isAnswered(value) ? 1 : 0;

        case kAsioEngineVersion:
            return asioVersion;

        case kAsioResetRequest:
            requests.reset = true;
            return 1;

        case kAsioBufferSizeChange:
            requests.blockSize = static_cast<int>(value);
            requests.bufferSizeChange = true;
            return 1;

        case kAsioLatenciesChanged:
            requests.latenciesChanged = true;
            return 1;

        case kAsioResyncRequest:
        case kAsioOverload:
            overloaded = true;
            return 1;

        case kAsioSupportsTimeInfo:
            return 1;

        default:
            return 0;
    }
}

void DriverStream::bufferSwitch(long half, ASIOBool) noexcept
{
    auto entered = ScopedCallback {};

    if (entered.stream != nullptr && entered.stream->processing)
        entered.stream->process(half == 0 ? 0 : 1);
}

ASIOTime* DriverStream::bufferSwitchTimeInfo(ASIOTime*,
                                             long half,
                                             ASIOBool processNow) noexcept
{
    bufferSwitch(half, processNow);
    return nullptr;
}

void DriverStream::sampleRateDidChange(ASIOSampleRate) noexcept
{
    auto entered = ScopedCallback {};

    if (entered.stream != nullptr)
        entered.stream->requests.sampleRateChange = true;
}

long DriverStream::asioMessage(long selector, long value, void*, double*) noexcept
{
    auto entered = ScopedCallback {};
    return entered.stream != nullptr ? entered.stream->answer(selector, value) : 0;
}

} // namespace MakeASound::ASIO
