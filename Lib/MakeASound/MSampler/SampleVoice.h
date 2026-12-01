#pragma once

#include "Sample.h"

namespace MakeASound::MSampler
{

// One playing Sample: a read position in the sample's own frames, stepped by the
// ratio of its rate to the device's and read with linear interpolation, a fixed
// gain and a linear fade used to stop or pause without a click. The voice holds
// its sample by SamplePtr, so it keeps it alive while it plays; dropping that
// reference is only an atomic decrement, since the reaper always holds the last
// one (see MessageThreadPtr.h). Everything is audio-thread code and never
// allocates, locks or frees.
//
// Channel mapping into the output (see addTo): a one-channel output gets the
// average of the sample's channels; otherwise a mono sample goes to channels 0
// and 1, and a sample with more channels maps channel c onto output channel c
// for as many channels as both have. Any other output channel is left alone.
class SampleVoice
{
public:
    // Starts the sample from frame 0 at full fade. deviceRate is the rate the
    // output runs at; a rate <= 0 plays the sample unresampled. A null or empty
    // sample leaves the voice inactive.
    void start(SamplePtr sampleToPlay,
               double deviceRate,
               bool shouldLoop,
               float gainToUse) noexcept;

    // Re-derives the step for a new output rate, keeping the position.
    void setDeviceRate(double deviceRate) noexcept;

    // Fades to silence over fadeSamples, then finishes (stop) or holds its
    // position (pause). 0 samples acts at once. resume() fades back in.
    void stop(int fadeSamples) noexcept;
    void pause(int fadeSamples) noexcept;
    void resume(int fadeSamples) noexcept;

    // Drops the sample at once.
    void clear() noexcept;

    // Adds the next output.getNumSamples() frames into output. Returns false once
    // the voice has finished: it reached the end of a one-shot, or a stop's fade
    // ran out. A paused voice adds nothing and stays active.
    bool addTo(Buffer& output) noexcept;

    bool isActive() const noexcept { return sample != nullptr; }
    bool isPaused() const noexcept { return paused; }
    bool isLooping() const noexcept { return looping; }
    bool isStopping() const noexcept { return fadeAction == FadeAction::Stop; }
    const SamplePtr& getSample() const noexcept { return sample; }

    // In the sample's frames, fractional.
    double getPosition() const noexcept { return position; }

private:
    enum class FadeAction
    {
        None,
        Stop,
        Pause
    };

    void fadeTo(float target, int fadeSamples, FadeAction action) noexcept;
    bool advanceFade() noexcept;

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
