#include "VoiceEngine.h"

#include <algorithm>
#include <cmath>

namespace VoiceProbe
{
namespace
{
constexpr auto floorDb = -120.f;

float toDb(float power)
{
    return power > 1e-12f ? 10.f * std::log10(power) : floorDb;
}

// Per-block smoothing coefficient for a time constant, at this block's length.
float coefficient(int samples, int rate, float seconds)
{
    return 1.f - std::exp(-static_cast<float>(samples) / (rate * seconds));
}
} // namespace

VoiceEngine::VoiceEngine()
{
    config = manager.getDefaultDuplexConfig();
    config.sampleRate = 16000;
    config.maxBlockSize = 256;
    config.voiceProcessing.enabled = true;
}

VoiceEngine::~VoiceEngine()
{
    manager.stop();
}

MS::Error VoiceEngine::start()
{
    lastError = manager.start(config, [this](auto& info) { audioCallback(info); });
    return lastError;
}

MS::Error VoiceEngine::reopen()
{
    lastError = manager.setConfig(config);
    return lastError;
}

void VoiceEngine::setVoiceProcessing(bool enabled)
{
    // The voice stream leaves the session in VoiceChat, which tunes the route for
    // voice even without the unit; the comparison wants it back at Default.
    auto session = manager.getSessionConfig();
    session.mode = enabled
                       ? std::optional<MS::SessionMode> {}
                       : std::optional<MS::SessionMode> {MS::SessionMode::Default};
    manager.setSessionConfig(session);

    auto options = config.voiceProcessing;
    options.enabled = enabled;
    config.voiceProcessing = options;
    lastError = manager.setVoiceProcessingOptions(options);
}

void VoiceEngine::setBypass(bool shouldBypass)
{
    config.voiceProcessing.bypass = shouldBypass;
    lastError = manager.setVoiceProcessingOptions(config.voiceProcessing);
}

void VoiceEngine::setAutomaticGainControl(bool enabled)
{
    config.voiceProcessing.automaticGainControl = enabled;
    lastError = manager.setVoiceProcessingOptions(config.voiceProcessing);
}

void VoiceEngine::setSampleRate(int rate)
{
    config.sampleRate = rate;
    reopen();
}

void VoiceEngine::audioCallback(MS::AudioCallbackInfo& info)
{
    auto rate = info.sampleRate > 0 ? info.sampleRate : 48000;

    if (rate != preparedRate)
    {
        signal.prepare(rate);
        preparedRate = rate;
    }

    auto output = info.getOutput();
    auto input = info.getInput();
    auto gain = signalLevel.load(std::memory_order_relaxed);
    auto speech = speechLike.load(std::memory_order_relaxed);

    auto inputPower = 0.f;
    auto outputPower = 0.f;

    for (auto i = 0; i < info.numSamples; ++i)
    {
        auto value = signal.next(speech) * gain;
        outputPower += value * value;

        for (auto channel: output)
            channel[i] = value;

        if (info.numInputs > 0)
        {
            auto sample = input.getChannel(0)[i];
            inputPower += sample * sample;
        }
    }

    if (info.numSamples > 0)
    {
        inputPower /= static_cast<float>(info.numSamples);
        outputPower /= static_cast<float>(info.numSamples);

        auto release = coefficient(info.numSamples, rate, 0.3f);
        micEnvelope = inputPower > micEnvelope
                          ? inputPower
                          : micEnvelope + (inputPower - micEnvelope) * release;
        outputEnvelope =
            outputPower > outputEnvelope
                ? outputPower
                : outputEnvelope + (outputPower - outputEnvelope) * release;

        micPower +=
            (inputPower - micPower) * coefficient(info.numSamples, rate, 2.f);
    }

    micLevel.store(toDb(micEnvelope), std::memory_order_relaxed);
    micAverage.store(toDb(micPower), std::memory_order_relaxed);
    outputLevel.store(toDb(outputEnvelope), std::memory_order_relaxed);
    callbacks.fetch_add(1, std::memory_order_relaxed);
}

std::string describe(VoiceEngine& engine)
{
    auto& manager = engine.getManager();

    auto text = std::string(manager.isUsingVoiceProcessing() ? "voice processing"
                                                             : "miniaudio")
                + (manager.isRunning() ? ", running " : ", stopped ")
                + std::to_string(manager.getStreamSampleRate()) + " Hz, block "
                + std::to_string(manager.getStreamBlockSize()) + ", "
                + std::to_string(engine.getCallbacks()) + " callbacks";

    if (manager.getLastError() != MS::Error::NoError)
        text += ", error: " + MS::getErrorMessage(manager.getLastError());

    if (auto session = MS::getSessionState(); session.available)
        text += ", session " + std::string(Miro::enumToString(session.category))
                + " / " + std::string(Miro::enumToString(session.mode));

    return text;
}

} // namespace VoiceProbe
