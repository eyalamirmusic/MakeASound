#pragma once

#include "AudioTap.h"

namespace Visualizer
{

// One editor's reading of an AudioTap into its analyzer. Message thread.
class AnalysisFeed
{
public:
    explicit AnalysisFeed(AudioTap& tapToUse);

    // Skips the audio that came while nothing was drawn.
    void restart() noexcept;

    // Adds the audio that came since the last call, or silence once the host has
    // stopped processing.
    void feed(MakeASound::GPUSpectrumAnalyzer& analyzer,
              double elapsedSeconds,
              float gain) noexcept;

private:
    int addNewAudio(MakeASound::GPUSpectrumAnalyzer& analyzer, float gain) noexcept;
    void addSilence(MakeASound::GPUSpectrumAnalyzer& analyzer,
                    double seconds) noexcept;

    AudioTap& tap;
    std::int64_t position = 0;
    double secondsWithoutAudio = 0.0;
    MakeASound::Vector<float> scratch;
};

} // namespace Visualizer
