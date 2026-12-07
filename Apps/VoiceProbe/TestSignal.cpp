#include "TestSignal.h"

#include <MakeASound/Common/Math.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace VoiceProbe
{
namespace
{
constexpr auto pi = std::numbers::pi_v<float>;
constexpr auto twoPi = MakeASound::Math::twoPi<float>;

constexpr auto toneHz = 440.f;

// First three formants of five vowels (Peterson and Barney, adult male), enough for
// the output to read as speech to a voice processor.
constexpr float vowelFormants[5][3] = {{730.f, 1090.f, 2440.f},
                                       {270.f, 2290.f, 3010.f},
                                       {300.f, 870.f, 2240.f},
                                       {530.f, 1840.f, 2480.f},
                                       {570.f, 840.f, 2410.f}};

constexpr float formantBandwidths[3] = {90.f, 110.f, 170.f};

constexpr auto formantUpdateInterval = 32;
} // namespace

void TestSignal::Resonator::setup(float hertz,
                                  float bandwidth,
                                  float sampleRate) noexcept
{
    auto radius = std::exp(-pi * bandwidth / sampleRate);
    a1 = 2.f * radius * std::cos(twoPi * hertz / sampleRate);
    a2 = -radius * radius;
    gain = 1.f - radius;
}

float TestSignal::Resonator::process(float input) noexcept
{
    auto output = gain * input + a1 * y1 + a2 * y2;
    y2 = y1;
    y1 = output;
    return output;
}

void TestSignal::prepare(int sampleRateToUse) noexcept
{
    sampleRate = static_cast<float>(std::max(sampleRateToUse, 8000));
    syllableSample = 0;
    syllableLength = 1;
    samplesUntilUpdate = 0;
}

float TestSignal::next(bool speechLike) noexcept
{
    return speechLike ? nextSpeech() : nextTone();
}

float TestSignal::nextTone() noexcept
{
    auto value = std::sin(tonePhase) * 0.5f;
    tonePhase += twoPi * toneHz / sampleRate;

    if (tonePhase >= twoPi)
        tonePhase -= twoPi;

    return value;
}

void TestSignal::startSyllable() noexcept
{
    ++syllableCount;
    vowel = (vowel + 2 + syllableCount % 3) % 5;

    // About four syllables a second, with a breath after every fifth.
    auto seconds = syllableCount % 5 == 0 ? 0.7f : 0.22f + 0.04f * (vowel % 3);
    syllableLength = std::max(1, static_cast<int>(seconds * sampleRate));
    voicedLength = static_cast<int>(0.22f * sampleRate * 0.8f);
    syllableSample = 0;
}

void TestSignal::updateFormants() noexcept
{
    for (auto i = 0; i < 3; ++i)
    {
        formants[i] += (vowelFormants[vowel][i] - formants[i]) * 0.08f;
        resonators[i].setup(formants[i], formantBandwidths[i], sampleRate);
    }
}

float TestSignal::nextSpeech() noexcept
{
    if (syllableSample >= syllableLength)
        startSyllable();

    if (--samplesUntilUpdate <= 0)
    {
        updateFormants();
        samplesUntilUpdate = formantUpdateInterval;
    }

    auto envelope = 0.f;

    if (syllableSample < voicedLength)
    {
        auto position =
            static_cast<float>(syllableSample) / static_cast<float>(voicedLength);
        envelope = std::sin(pi * position);
        envelope *= envelope;
    }

    ++syllableSample;
    time += 1.f / sampleRate;

    if (time > 1000.f)
        time = 0.f;

    // A pitch that drifts the way an intonation contour does.
    auto pitch = 120.f + 25.f * std::sin(twoPi * 0.6f * time)
                 + 8.f * static_cast<float>(vowel);

    glottalPhase += pitch / sampleRate;

    if (glottalPhase >= 1.f)
        glottalPhase -= 1.f;

    // Rosenberg-style pulse, differentiated for the lips' radiation.
    auto pulse = 0.f;

    if (glottalPhase < 0.4f)
    {
        auto opening = std::sin(pi * glottalPhase / 0.4f);
        pulse = opening * opening;
    }

    auto source = (pulse - previousPulse) * 8.f;
    previousPulse = pulse;

    noiseState = noiseState * 1664525u + 1013904223u;
    auto noise = static_cast<float>(noiseState >> 8) / 8388608.f - 1.f;
    source += noise * 0.04f;

    auto voiced = 0.f;

    for (auto& resonator: resonators)
        voiced += resonator.process(source);

    return std::tanh(voiced * envelope * 0.5f) * 0.7f;
}

} // namespace VoiceProbe
