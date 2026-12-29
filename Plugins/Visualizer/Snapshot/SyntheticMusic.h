#pragma once

#include <MakeASound/MakeASoundCore.h>

#include <random>

namespace Visualizer
{

// A kick, a moving bass line, chords and noise hats at 120 BPM, the same every time.
class SyntheticMusic
{
public:
    explicit SyntheticMusic(double sampleRateToUse);

    // Fills every channel with what comes next.
    void render(MakeASound::Buffer& destination);

private:
    double getNextSample();

    double sampleRate;
    double time = 0.0;
    double bassPhase = 0.0;
    double kickPhase = 0.0;
    std::minstd_rand noise {1234u};
    double previousNoise = 0.0;
};

} // namespace Visualizer
