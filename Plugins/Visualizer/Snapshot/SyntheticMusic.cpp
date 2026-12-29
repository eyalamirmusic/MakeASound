#include "SyntheticMusic.h"

#include <array>
#include <cmath>
#include <numbers>

namespace Visualizer
{
namespace
{
constexpr auto beatSeconds = 0.5;
constexpr auto fullTurn = 2.0 * std::numbers::pi;

double getNoteFrequency(int note)
{
    return 440.0 * std::exp2((note - 69) / 12.0);
}

double getHarmonicTone(double phase, int numHarmonics, double brightness)
{
    auto sum = 0.0;
    auto amplitude = 1.0;

    for (auto harmonic = 1; harmonic <= numHarmonics; ++harmonic)
    {
        sum += amplitude * std::sin(fullTurn * phase * harmonic) / harmonic;
        amplitude *= brightness;
    }

    return sum;
}

using ChordNotes = std::array<int, 4>;

const ChordNotes& getChordAt(double time)
{
    static constexpr auto chords = std::array {ChordNotes {57, 60, 64, 71},
                                               ChordNotes {53, 57, 60, 67},
                                               ChordNotes {60, 64, 67, 74},
                                               ChordNotes {55, 59, 62, 69}};
    auto index = static_cast<std::size_t>(time / (2.0 * beatSeconds));
    return chords[index % chords.size()];
}
} // namespace

SyntheticMusic::SyntheticMusic(double sampleRateToUse)
    : sampleRate(sampleRateToUse)
{
}

void SyntheticMusic::render(MakeASound::Buffer& destination)
{
    for (auto i = 0; i < destination.getNumSamples(); ++i)
    {
        auto sample = static_cast<float>(getNextSample());

        for (auto channel: destination)
            channel[i] = sample;
    }
}

double SyntheticMusic::getNextSample()
{
    constexpr auto bassSteps = std::array {0, 0, 12, 7, 0, 10, 12, 3};

    auto sinceBeat = std::fmod(time, beatSeconds);
    auto eighth = static_cast<std::size_t>(time / (beatSeconds * 0.5));
    auto sinceEighth = std::fmod(time, beatSeconds * 0.5);
    auto& chord = getChordAt(time);

    kickPhase =
        sinceBeat < 1.0 / sampleRate
            ? 0.0
            : kickPhase + (48.0 + 130.0 * std::exp(sinceBeat * -38.0)) / sampleRate;
    auto kick = std::sin(fullTurn * kickPhase) * std::exp(sinceBeat * -9.0);

    auto bassNote = chord[0] - 24 + bassSteps[eighth % bassSteps.size()];
    bassPhase += getNoteFrequency(bassNote) / sampleRate;
    auto bass = getHarmonicTone(bassPhase, 12, 0.86) * std::exp(sinceEighth * -5.0);

    auto pad = 0.0;

    for (auto note: chord)
        for (auto detune: {0.996, 1.004})
            pad += getHarmonicTone(
                getNoteFrequency(note + 12) * detune * time, 10, 0.92);

    auto white = noise() / 1073741824.0 - 1.0;
    auto hiss = white - previousNoise;
    previousNoise = white;
    auto hatDecay = eighth % 2 == 0 ? 55.0 : 16.0;
    auto hat = hiss * std::exp(sinceEighth * -hatDecay);

    time += 1.0 / sampleRate;

    auto ducking = 1.0 - 0.6 * std::exp(sinceBeat * -7.0);
    return 0.42 * kick + 0.17 * bass + 0.028 * pad * ducking + 0.075 * hat;
}

} // namespace Visualizer
