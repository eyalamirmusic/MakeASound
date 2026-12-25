#include "ConvolutionCases.h"

#include "Measurement.h"
#include "Noise.h"
#include "Playback.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>

namespace ConvolutionBench
{
namespace
{
using MakeASound::DSP::Convolver;
using MakeASound::DSP::ConvolverLatency;
using MakeASound::DSP::PartitionedImpulseResponse;
using MakeASound::DSP::Detail::PartitionLength;

// After this many calls, every call length here is back at a partition's start.
constexpr auto callsPerPass = 128;

struct Case
{
    ConvolverLatency latency;
    int blockSize;
    int callSize;
    int responseSize;

    int getLatencyInSamples() const noexcept
    {
        return latency == ConvolverLatency::Zero ? 0 : blockSize;
    }

    int getSamplesPerPass() const noexcept { return callsPerPass * callSize; }
};

// The largest difference from direct convolution at some positions, relative to the
// output's peak.
double measureError(const Case& testCase,
                    ConstChannel input,
                    ConstChannel response,
                    ConstChannel output)
{
    constexpr auto numDirectPositions = 1001;

    auto error = 0.0;
    auto latency = testCase.getLatencyInSamples();
    auto lastPosition = input.size() - latency - 1;

    for (auto index = 0; index < numDirectPositions; ++index)
    {
        auto position = static_cast<int>(static_cast<double>(lastPosition) * index
                                         / (numDirectPositions - 1));
        auto expected = convolveDirectly(input, response, position);

        error = std::max(error, std::abs(output[position + latency] - expected));
    }

    return error / getPeak(output);
}

const char* getName(ConvolverLatency latency) noexcept
{
    return latency == ConvolverLatency::Zero ? "zero" : "part";
}

void printHeader()
{
    std::printf(
        "\nConvolution, ns per sample, worst call in us: repeatable (each call at\n"
        "its quickest over the passes) and seen\n"
        "| mode | block | call |     IR |      med |      min |    worst |     seen "
        "|   error |\n"
        "|---|---|---|---|---|---|---|---|---|\n");
}

bool runCase(const Case& testCase)
{
    constexpr auto numCallTimingPasses = 32;

    auto response = makeDecayingNoise(testCase.responseSize, responseSeed);
    auto convolver = Convolver {std::make_shared<PartitionedImpulseResponse>(
                                    asChannel(response), testCase.blockSize),
                                testCase.latency};

    auto samplesPerPass = testCase.getSamplesPerPass();
    auto samplesToFill = testCase.responseSize + 4 * testCase.blockSize;
    auto numFillingPasses = (samplesToFill - 1) / samplesPerPass + 1;
    auto input = makeNoise(numFillingPasses * samplesPerPass, inputSeed);
    auto output = convolveInCalls(convolver, input, testCase.callSize);
    auto error = measureError(
        testCase, asChannel(input), asChannel(response), asChannel(output));
    auto isCorrect = error <= largestAcceptedError;

    auto player = Player {convolver, testCase.callSize, callsPerPass};
    auto timing = measure(std::ref(player));
    auto callTimes = CallTimes {callsPerPass};

    for (auto pass = 0; pass < numCallTimingPasses; ++pass)
        player.timeEachCall(callTimes);

    std::printf(
        "| %s | %4d | %4d | %6d | %8.2f | %8.2f | %8.2f | %8.2f | %.1e |%s\n",
        getName(testCase.latency),
        testCase.blockSize,
        testCase.callSize,
        testCase.responseSize,
        timing.median / samplesPerPass,
        timing.minimum / samplesPerPass,
        callTimes.getWorstRepeatable() / nanosecondsPerMicrosecond,
        callTimes.getWorstSeen() / nanosecondsPerMicrosecond,
        error,
        isCorrect ? "" : " WRONG OUTPUT");
    std::fflush(stdout);
    return isCorrect;
}

void comparePartitionLengths(const Case& testCase)
{
    auto response = makeDecayingNoise(testCase.responseSize, responseSeed);

    auto makeConvolver = [&](PartitionLength partitionLength)
    {
        return Convolver {
            std::make_shared<PartitionedImpulseResponse>(
                asChannel(response), testCase.blockSize, partitionLength),
            testCase.latency};
    };

    auto oneBlock = makeConvolver(PartitionLength::OneBlock);
    auto threeBlocks = makeConvolver(PartitionLength::ThreeBlocks);
    auto oneBlockPlayer = Player {oneBlock, testCase.callSize, callsPerPass};
    auto threeBlocksPlayer = Player {threeBlocks, testCase.callSize, callsPerPass};

    auto samplesPerPass = testCase.getSamplesPerPass();
    auto timings =
        measureInTurns({std::ref(oneBlockPlayer), std::ref(threeBlocksPlayer)});
    auto oneBlockTime = timings[0].minimum / samplesPerPass;
    auto threeBlocksTime = timings[1].minimum / samplesPerPass;

    std::printf("| %s | %4d | %4d | %6d | %8.2f | %8.2f | %5.2f |\n",
                getName(testCase.latency),
                testCase.blockSize,
                testCase.callSize,
                testCase.responseSize,
                oneBlockTime,
                threeBlocksTime,
                threeBlocksTime / oneBlockTime);
    std::fflush(stdout);
}
} // namespace

bool runConvolutionCases()
{
    constexpr int responseSizes[] = {512, 6000, 48000, 240000};
    constexpr int blockSizes[] = {32, 64, 128, 256, 512, 1024, 2048};

    struct ShortCalls
    {
        int blockSize;
        int callSize;
    };

    constexpr ShortCalls shortCalls[] = {{128, 32}, {512, 64}, {512, 100}};

    auto allCorrect = true;
    printHeader();

    for (auto latency: {ConvolverLatency::Zero, ConvolverLatency::OneBlock})
        for (auto blockSize: blockSizes)
            for (auto responseSize: responseSizes)
                allCorrect &= runCase({latency, blockSize, blockSize, responseSize});

    for (auto [blockSize, callSize]: shortCalls)
        for (auto responseSize: responseSizes)
            allCorrect &=
                runCase({ConvolverLatency::Zero, blockSize, callSize, responseSize});

    return allCorrect;
}

void runPartitionLengthCases()
{
    constexpr int blockSizes[] = {2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048};
    constexpr int numBlocks[] = {1, 2, 3, 4, 6, 8, 12, 16, 20, 24, 32, 40, 48, 96};
    constexpr int longResponses[] = {6000, 48000, 240000};

    std::printf("\nPartition lengths, lowest ns per sample, ratio = 3 blocks / 1\n"
                "| mode | block | call |     IR |  1 block | 3 blocks | ratio |\n"
                "|---|---|---|---|---|---|---|\n");

    for (auto latency: {ConvolverLatency::Zero, ConvolverLatency::OneBlock})
    {
        for (auto blockSize: blockSizes)
        {
            for (auto count: numBlocks)
                comparePartitionLengths(
                    {latency, blockSize, blockSize, count * blockSize});

            for (auto responseSize: longResponses)
                comparePartitionLengths(
                    {latency, blockSize, blockSize, responseSize});
        }
    }

    for (auto blockSize: {64, 128, 256})
        for (auto callSize: {blockSize / 4, blockSize / 2})
            for (auto count: numBlocks)
                comparePartitionLengths({ConvolverLatency::Zero,
                                         blockSize,
                                         callSize,
                                         count * blockSize});

    for (auto responseSize: longResponses)
        comparePartitionLengths({ConvolverLatency::Zero, 128, 32, responseSize});
}

} // namespace ConvolutionBench
