#include "Engine.h"

#include <algorithm>

namespace MakeASound
{

Engine::Engine(DeviceManager& devicesToUse, MidiManager& midiToUse)
    : devices(devicesToUse)
    , midi(&midiToUse)
{
}

Engine::Engine(DeviceManager& devicesToUse)
    : devices(devicesToUse)
{
}

Engine::~Engine()
{
    stop();
}

void Engine::prepare(Processor& processorToUse, int sampleRate, int maxBlockSize)
{
    processor = &processorToUse;

    spec = {static_cast<double>(sampleRate),
            maxBlockSize,
            processorToUse.getBusLayout()};

    context.prepare(spec.layout);
    inputTable.resize(spec.layout.getMainInputChannels());
    outputTable.resize(spec.layout.getMainOutputChannels());
    silence.setSize(1, maxBlockSize);
    bin.setSize(1, maxBlockSize);
    midiSync.reset();

    restartPending.clear();
    pendingSampleRate = 0;
    pendingBlockSize = 0;

    processorToUse.prepare(spec);
}

Error Engine::start(const StreamConfig& configToUse, Processor& processorToUse)
{
    config = configToUse;

    if (config.maxBlockSize <= 0)
        config.maxBlockSize = defaultBlockSize;

    return open(processorToUse, config.sampleRate, config.maxBlockSize, 0);
}

Error Engine::restart()
{
    if (processor == nullptr)
        return Error::INVALID_USE;

    auto rate = pendingSampleRate.load();
    auto block = pendingBlockSize.load();

    return open(*processor,
                rate > 0 ? rate : config.sampleRate,
                block > 0 ? block : config.maxBlockSize,
                block);
}

Error Engine::open(Processor& processorToUse,
                   int sampleRate,
                   int maxBlockSize,
                   int minBlockSize)
{
    devices.stop();

    auto streamConfig = config;

    if (processorToUse.getBusLayout().inputs.empty())
        streamConfig.input.reset();

    prepare(processorToUse, sampleRate, maxBlockSize);

    auto callback = [this](auto& info) { process(info); };
    auto error = devices.start(streamConfig, callback);

    if (error != Error::NoError)
        return error;

    auto rate = devices.getStreamSampleRate();
    auto block = std::max(devices.getStreamBlockSize(), minBlockSize);

    if (rate > 0 && block > 0
        && (rate != spec.sampleRate || block != spec.maxBlockSize))
    {
        devices.stop();
        prepare(processorToUse, rate, block);
        error = devices.start(streamConfig, callback);
    }

    return error;
}

void Engine::stop()
{
    devices.stop();

    restartPending.clear();
    pendingSampleRate = 0;
    pendingBlockSize = 0;
}

bool Engine::takeRestartRequest() noexcept
{
    return restartPending.take();
}

bool Engine::isRunning() const
{
    return devices.isRunning();
}

void Engine::process(AudioCallbackInfo& info) noexcept
{
    if (processor == nullptr)
    {
        info.getOutput().clear();
        return;
    }

    if (!fits(info))
    {
        requestRestart(info);
        info.getOutput().clear();
        drainMidi(info);
        silenced = true;
        return;
    }

    if (info.dirty || silenced)
    {
        processor->reset();
        midiSync.reset();
        silenced = false;
    }

    context.clearMidi();
    drainMidi(info);

    if (midi != nullptr && !context.midiIn.empty())
    {
        auto& midiIn = context.midiIn[0];

        for (auto& evt: midiSync.events())
            midiIn.add(evt.event);

        midiIn.sortByOffset();
    }

    bindBuses(info);
    processor->process(context);
}

void Engine::drainMidi(const AudioCallbackInfo& info) noexcept
{
    if (midi != nullptr)
        midiSync.drainForBlock(*midi, info.numSamples, info.sampleRate);
}

bool Engine::fits(const AudioCallbackInfo& info) const noexcept
{
    return info.sampleRate == spec.sampleRate
           && info.maxBlockSize <= spec.maxBlockSize
           && info.numSamples <= spec.maxBlockSize;
}

// Audio thread; the host thread clears these only with the stream stopped.
void Engine::requestRestart(const AudioCallbackInfo& info) noexcept
{
    auto block = std::max({info.maxBlockSize,
                           info.numSamples,
                           pendingBlockSize.load(std::memory_order_relaxed)});

    pendingSampleRate.store(info.sampleRate, std::memory_order_relaxed);
    pendingBlockSize.store(block, std::memory_order_relaxed);
    restartPending.raise();
}

void Engine::bindBuses(AudioCallbackInfo& info) noexcept
{
    auto numSamples = info.numSamples;

    if (!context.inputs.empty())
    {
        auto channels = spec.layout.getMainInputChannels();
        auto feed = std::min(channels, info.numInputs);

        if (feed == 0)
            silence.getSubBuffer(0, numSamples).clear();

        auto* spare =
            feed > 0 ? info.inputChannels[0] : silence.getChannelPointer(0);

        for (auto ch = 0; ch < channels; ++ch)
            inputTable[ch] = ch < feed ? info.inputChannels[ch] : spare;

        context.inputs[0].referTo(inputTable.data(), channels, numSamples);
    }

    auto busChannels = 0;

    if (!context.outputs.empty())
    {
        busChannels = spec.layout.getMainOutputChannels();
        auto write = std::min(busChannels, info.numOutputs);

        for (auto ch = 0; ch < busChannels; ++ch)
            outputTable[ch] =
                ch < write ? info.outputChannels[ch] : bin.getChannelPointer(0);

        auto& output = context.outputs[0];
        output.referTo(outputTable.data(), busChannels, numSamples);
        output.clear();
    }

    if (info.numOutputs > busChannels)
        info.getOutput()
            .getChannelSubset(busChannels, info.numOutputs - busChannels)
            .clear();
}

} // namespace MakeASound
