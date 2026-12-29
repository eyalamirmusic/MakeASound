#include "AnalysisFeed.h"

#include <cmath>

namespace Visualizer
{
namespace
{
constexpr auto scratchSize = 4096;
constexpr auto longestBlockSeconds = 0.15;
} // namespace

AnalysisFeed::AnalysisFeed(AudioTap& tapToUse)
    : tap(tapToUse)
{
    scratch.resize(scratchSize);
}

void AnalysisFeed::restart() noexcept
{
    position = tap.getPosition();
    secondsWithoutAudio = 0.0;
}

void AnalysisFeed::feed(MakeASound::GPUSpectrumAnalyzer& analyzer,
                        double elapsedSeconds,
                        float gain) noexcept
{
    if (addNewAudio(analyzer, gain) > 0)
    {
        secondsWithoutAudio = 0.0;
        return;
    }

    secondsWithoutAudio += elapsedSeconds;

    if (secondsWithoutAudio > longestBlockSeconds)
        addSilence(analyzer, elapsedSeconds);
}

int AnalysisFeed::addNewAudio(MakeASound::GPUSpectrumAnalyzer& analyzer,
                              float gain) noexcept
{
    auto sampleRate = tap.getSampleRate();

    auto addScaled = [&](MakeASound::ConstChannel samples)
    {
        for (auto start = 0; start < samples.size(); start += scratchSize)
        {
            auto size = std::min(samples.size() - start, scratchSize);

            for (auto i = 0; i < size; ++i)
                scratch[i] = samples[start + i] * gain;

            analyzer.addSamples({scratch.data(), size}, sampleRate);
        }
    };

    return tap.read(position, addScaled);
}

void AnalysisFeed::addSilence(MakeASound::GPUSpectrumAnalyzer& analyzer,
                              double seconds) noexcept
{
    auto sampleRate = tap.getSampleRate();
    auto remaining = std::min(static_cast<int>(std::lround(seconds * sampleRate)),
                              analyzer.getOptions().fftSize);

    std::fill(scratch.begin(), scratch.end(), 0.f);

    while (remaining > 0)
    {
        auto size = std::min(remaining, scratchSize);
        analyzer.addSamples({scratch.data(), size}, sampleRate);
        remaining -= size;
    }
}

} // namespace Visualizer
