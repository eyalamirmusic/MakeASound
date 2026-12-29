#pragma once

#include "TestSignal.h"

#include <MakeASound/MakeASound.h>

#include <atomic>
#include <string>

namespace VoiceProbe
{
namespace MS = MakeASound;

// A duplex stream that plays a test signal and measures the microphone, with voice
// processing switchable: on, Apple's echo canceller should take the signal back out
// of the microphone, and the mic level drops while it plays.
class VoiceEngine
{
public:
    VoiceEngine();
    ~VoiceEngine();

    MS::Error start();

    // Re-opens the stream: the voice-processing unit and miniaudio are different
    // backends.
    void setVoiceProcessing(bool enabled);

    // Applied to the running unit in place.
    void setBypass(bool shouldBypass);
    void setAutomaticGainControl(bool enabled);

    void setSampleRate(int rate);

    const MS::StreamConfig& getConfig() const { return config; }
    MS::DeviceManager& getManager() { return manager; }
    MS::Error getLastError() const { return lastError; }

    // dBFS. The level follows the signal (instant attack, slow release); the
    // average is over the last couple of seconds, which is the number to compare
    // between voice processing on and off.
    float getMicLevel() const { return micLevel.load(); }
    float getMicAverage() const { return micAverage.load(); }
    float getOutputLevel() const { return outputLevel.load(); }
    long long getCallbacks() const { return callbacks.load(); }

    // Silent until turned up.
    std::atomic<float> signalLevel {0.f};
    std::atomic<bool> speechLike {true};

private:
    void audioCallback(MS::AudioCallbackInfo& info);
    MS::Error reopen();

    MS::DeviceManager manager;
    MS::StreamConfig config;
    MS::Error lastError = MS::Error::NoError;

    TestSignal signal;
    int preparedRate = 0;
    float micPower = 0.f;
    float micEnvelope = 0.f;
    float outputEnvelope = 0.f;

    std::atomic<float> micLevel {-120.f};
    std::atomic<float> micAverage {-120.f};
    std::atomic<float> outputLevel {-120.f};
    std::atomic<long long> callbacks {0};
};

std::string describe(VoiceEngine& engine);

} // namespace VoiceProbe
