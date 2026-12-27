#pragma once

#include "Sample.h"

namespace MakeASound::MSampler
{

// Audio thread only.
class SampleVoice
{
public:
    // A deviceRate <= 0 plays unresampled.
    void start(SamplePtr sampleToPlay,
               double deviceRate,
               bool shouldLoop,
               float gainToUse) noexcept;

    void setDeviceRate(double deviceRate) noexcept;

    // fadeSamples of 0 acts at once.
    void stop(int fadeSamples) noexcept;
    void pause(int fadeSamples) noexcept;
    void resume(int fadeSamples) noexcept;

    void clear() noexcept;

    // Mixes into output; false once the voice has finished.
    bool addTo(Buffer& output) noexcept;

    bool isActive() const noexcept { return sample != nullptr; }
    bool isPaused() const noexcept { return paused; }
    bool isLooping() const noexcept { return looping; }
    bool isStopping() const noexcept { return fadeAction == FadeAction::Stop; }
    const SamplePtr& getSample() const noexcept { return sample; }

    // In the sample's frames.
    double getPosition() const noexcept { return position; }

private:
    enum class FadeAction
    {
        None,
        Stop,
        Pause
    };

    void fadeTo(float target, int fadeSamples, FadeAction action) noexcept;
    bool isFading() const noexcept { return fade != fadeTarget; }
    int advanceFade(float* levels, int maxCount) noexcept;
    void finishFade() noexcept;

    SamplePtr sample;
    double position = 0.0;
    double step = 1.0;
    float gain = 1.f;
    bool looping = false;
    bool paused = false;

    float fade = 1.f;
    float fadeTarget = 1.f;
    float fadeIncrement = 0.f;
    FadeAction fadeAction = FadeAction::None;
};

} // namespace MakeASound::MSampler
