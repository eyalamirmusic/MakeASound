#pragma once

namespace VoiceProbe
{

// What the probe plays for the echo canceller to remove: a steady tone, or a crude
// synthesized voice (a glottal pulse train through three formant resonators, in
// syllables with pauses), which is closer to what a voice app plays and what Apple's
// processing is tuned for. Allocation-free; runs on the audio thread.
class TestSignal
{
public:
    void prepare(int sampleRateToUse) noexcept;

    float next(bool speechLike) noexcept;

private:
    struct Resonator
    {
        void setup(float hertz, float bandwidth, float sampleRate) noexcept;
        float process(float input) noexcept;

        float gain = 0.f;
        float a1 = 0.f;
        float a2 = 0.f;
        float y1 = 0.f;
        float y2 = 0.f;
    };

    float nextTone() noexcept;
    float nextSpeech() noexcept;
    void startSyllable() noexcept;
    void updateFormants() noexcept;

    float sampleRate = 48000.f;

    float tonePhase = 0.f;

    float glottalPhase = 0.f;
    float previousPulse = 0.f;
    float time = 0.f;
    int syllableSample = 0;
    int syllableLength = 1;
    int voicedLength = 1;
    int syllableCount = 0;
    int vowel = 0;
    int samplesUntilUpdate = 0;
    float formants[3] {700.f, 1200.f, 2500.f};
    Resonator resonators[3];
    unsigned noiseState = 0x2545f491u;
};

} // namespace VoiceProbe
