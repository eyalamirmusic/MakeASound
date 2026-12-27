#include "VoiceCases.h"

#include "../ConvolutionBench/Measurement.h"
#include "../ConvolutionBench/Noise.h"

#include <MakeASound/MSampler/MSampler.h>

#include <algorithm>
#include <cstdio>

namespace SamplerBench
{
namespace
{
using MakeASound::Buffer;
using MakeASound::MSampler::SamplePtr;
using MakeASound::MSampler::SampleVoice;

constexpr auto deviceRate = 48000.0;
constexpr auto blocksPerPass = 64;
constexpr auto longSampleFrames = 48000;
constexpr auto shortLoopFrames = 100;

enum class Gain
{
    Steady,
    Fading
};

struct Case
{
    double step;
    int sampleChannels;
    int outputChannels;
    Gain gain;
    int sampleFrames;
    int blockSize;

    int getSamplesPerPass() const noexcept { return blocksPerPass * blockSize; }
};

SamplePtr makeNoiseSample(const Case& testCase)
{
    auto audio = Buffer {testCase.sampleChannels, testCase.sampleFrames};

    for (auto channel = 0; channel < testCase.sampleChannels; ++channel)
    {
        auto seed = static_cast<unsigned>(channel + 1);
        auto noise = ConvolutionBench::makeNoise(testCase.sampleFrames, seed);
        std::copy(noise.begin(), noise.end(), audio.getChannelPointer(channel));
    }

    return MakeASound::MSampler::makeSample(std::move(audio),
                                            deviceRate * testCase.step);
}

ConvolutionBench::Timing measureVoice(const Case& testCase)
{
    auto sample = makeNoiseSample(testCase);
    auto output = Buffer {testCase.outputChannels, testCase.blockSize};
    auto voice = SampleVoice {};

    return ConvolutionBench::measure(
        [&]
        {
            output.clear();
            voice.start(sample, deviceRate, true, 0.7f);

            if (testCase.gain == Gain::Fading)
                voice.stop(testCase.getSamplesPerPass() + 1);

            for (auto block = 0; block < blocksPerPass; ++block)
                voice.addTo(output);

            ConvolutionBench::consume(output[0][testCase.blockSize - 1]);
        });
}

void runCase(const Case& testCase)
{
    auto timing = measureVoice(testCase);

    std::printf("| %9.7f | %d to %d | %-6s | %6d | %5d | %7.3f | %7.3f |\n",
                testCase.step,
                testCase.sampleChannels,
                testCase.outputChannels,
                testCase.gain == Gain::Steady ? "steady" : "fading",
                testCase.sampleFrames,
                testCase.blockSize,
                timing.median / testCase.getSamplesPerPass(),
                timing.minimum / testCase.getSamplesPerPass());
    std::fflush(stdout);
}
} // namespace

void runVoiceCases()
{
    struct Layout
    {
        int sampleChannels;
        int outputChannels;
    };

    constexpr Layout layouts[] = {{1, 2}, {2, 2}, {2, 1}};
    constexpr double steps[] = {1.0, 1.0594631};

    std::printf(
        "\nOne looping voice, ns per output sample (all channels)\n"
        "| step      | layout | gain   |   loop | block |     med |     min |\n"
        "|---|---|---|---|---|---|---|\n");

    for (auto blockSize: {32, 256})
        for (auto frames: {longSampleFrames, shortLoopFrames})
            for (auto step: steps)
                for (auto [sampleChannels, outputChannels]: layouts)
                    for (auto gain: {Gain::Steady, Gain::Fading})
                        runCase({step,
                                 sampleChannels,
                                 outputChannels,
                                 gain,
                                 frames,
                                 blockSize});

    for (auto frames: {1, 2, 8})
        for (auto step: steps)
            runCase({step, 2, 2, Gain::Steady, frames, 256});
}

} // namespace SamplerBench
