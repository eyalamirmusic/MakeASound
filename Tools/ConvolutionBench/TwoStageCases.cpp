#include "TwoStageCases.h"

#include "Measurement.h"
#include "Noise.h"
#include "Playback.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <numeric>

namespace ConvolutionBench
{
namespace
{
using MakeASound::DSP::Convolver;
using MakeASound::DSP::PartitionedImpulseResponse;
using MakeASound::DSP::TwoStageConvolver;
using MakeASound::DSP::TwoStageImpulseResponse;

constexpr auto largestTailBlockSize = 16384;

struct TwoStageCase
{
    int blockSize;
    int callSize;
    int responseSize;
};

std::vector<int> getTailBlockSizes(const TwoStageCase& testCase)
{
    auto sizes = std::vector<int> {};

    for (auto headBlocks: {2, 4, 8, 16, 32})
    {
        auto size = headBlocks * testCase.blockSize;

        if (size <= largestTailBlockSize && size < testCase.responseSize)
            sizes.push_back(size);
    }

    return sizes;
}

int getDefaultTailBlockSize(ConstChannel response, int blockSize)
{
    auto prepared = TwoStageImpulseResponse {response, blockSize};
    return prepared.getTail() == nullptr ? 0 : prepared.getTail()->getBlockSize();
}

// Enough for a whole number of tail blocks, so that every pass costs the same.
int getCallsPerPass(int callSize, int tailBlockSize)
{
    constexpr auto fewestCalls = 128;

    auto callsPerCycle = std::lcm(callSize, tailBlockSize) / callSize;
    return ((fewestCalls - 1) / callsPerCycle + 1) * callsPerCycle;
}

class Contestant
{
public:
    Contestant(const char* nameToUse, int tailBlockSizeToUse)
        : name(nameToUse)
        , tailBlockSize(tailBlockSizeToUse)
    {
    }

    virtual ~Contestant() = default;

    virtual std::vector<float> convolve(const std::vector<float>& input) = 0;
    virtual void play() noexcept = 0;
    virtual void timeEachCall() noexcept = 0;
    virtual int getSamplesPerPass() const noexcept = 0;
    virtual const CallTimes& getCallTimes() const noexcept = 0;

    const char* name;

    // 0 for a uniform engine.
    int tailBlockSize;
};

template <typename Engine>
class ContestantFor final : public Contestant
{
public:
    ContestantFor(const char* nameToUse,
                  int tailBlockSizeToUse,
                  const TwoStageCase& testCase,
                  const typename Engine::ResponsePtr& response)
        : Contestant(nameToUse, tailBlockSizeToUse)
        , callSize(testCase.callSize)
        , callsPerPass(getCallsPerPass(
              callSize, std::max(tailBlockSizeToUse, testCase.blockSize)))
        , engine(response)
        , player(engine, callSize, callsPerPass)
        , callTimes(callsPerPass)
    {
    }

    std::vector<float> convolve(const std::vector<float>& input) override
    {
        return convolveInCalls(engine, input, callSize);
    }

    void play() noexcept override { player(); }
    void timeEachCall() noexcept override { player.timeEachCall(callTimes); }

    int getSamplesPerPass() const noexcept override
    {
        return callsPerPass * callSize;
    }

    const CallTimes& getCallTimes() const noexcept override { return callTimes; }

private:
    int callSize;
    int callsPerPass;
    Engine engine;
    Player<Engine> player;
    CallTimes callTimes;
};

using Contestants = std::vector<std::unique_ptr<Contestant>>;

Contestants makeContestants(const TwoStageCase& testCase, ConstChannel response)
{
    auto contestants = Contestants {};
    auto blockSize = testCase.blockSize;

    contestants.push_back(std::make_unique<ContestantFor<Convolver>>(
        "uniform",
        0,
        testCase,
        std::make_shared<PartitionedImpulseResponse>(response, blockSize)));

    for (auto tailBlockSize: getTailBlockSizes(testCase))
        contestants.push_back(std::make_unique<ContestantFor<TwoStageConvolver>>(
            "two-stage",
            tailBlockSize,
            testCase,
            std::make_shared<TwoStageImpulseResponse>(
                response, blockSize, tailBlockSize)));

    return contestants;
}

// Each engine against direct convolution at some positions, and against a uniform
// Convolver at all of them. The larger of the two, relative to the output's peak.
std::vector<double> measureErrors(const TwoStageCase& testCase,
                                  const Contestants& contestants,
                                  ConstChannel response)
{
    constexpr auto numDirectPositions = 101;

    auto samplesToFill = testCase.responseSize + 4 * largestTailBlockSize;
    auto numCalls = (samplesToFill - 1) / testCase.callSize + 1;
    auto input = makeNoise(numCalls * testCase.callSize, inputSeed);
    auto lastPosition = static_cast<double>(input.size() - 1);

    auto positions = std::vector<int> {};
    auto expected = std::vector<double> {};

    for (auto index = 0; index < numDirectPositions; ++index)
    {
        positions.push_back(
            static_cast<int>(lastPosition * index / (numDirectPositions - 1)));
        expected.push_back(
            convolveDirectly(asChannel(input), response, positions.back()));
    }

    auto uniform = Convolver {
        std::make_shared<PartitionedImpulseResponse>(response, testCase.blockSize)};
    const auto uniformOutput = convolveInCalls(uniform, input, testCase.callSize);
    auto peak = getPeak(asChannel(uniformOutput));
    auto errors = std::vector<double> {};

    for (auto& contestant: contestants)
    {
        const auto output = contestant->convolve(input);
        auto error =
            getLargestDifference(asChannel(output), asChannel(uniformOutput));

        for (auto index = std::size_t {0}; index < positions.size(); ++index)
            error = std::max(
                error,
                std::abs(asChannel(output)[positions[index]] - expected[index]));

        errors.push_back(error / peak);
    }

    return errors;
}

std::vector<Timing> measureTimings(const Contestants& contestants)
{
    auto passes = std::vector<Pass> {};

    for (auto& contestant: contestants)
        passes.push_back([&contestant] { contestant->play(); });

    return measureInTurns(passes);
}

void timeCalls(const Contestants& contestants)
{
    constexpr auto numPasses = 32;

    for (auto pass = 0; pass < numPasses; ++pass)
        for (auto& contestant: contestants)
            contestant->timeEachCall();
}

void printTwoStageHeader()
{
    std::printf(
        "\nUniform and two-stage convolution without latency, ns per sample. Worst\n"
        "call in us: repeatable (each call at its quickest over the passes), its\n"
        "share of the call's duration at 48 kHz, and seen. * is the default tail.\n"
        "| block | call |     IR | engine    |  tail |      med |      min "
        "|    worst | %% of time |     seen |   error |\n"
        "|---|---|---|---|---|---|---|---|---|---|---|\n");
}

bool runTwoStageCase(const TwoStageCase& testCase)
{
    constexpr auto microsecondsPerSample = 1.0e6 / 48000.0;

    const auto response = makeDecayingNoise(testCase.responseSize, responseSeed);
    auto contestants = makeContestants(testCase, asChannel(response));
    auto errors = measureErrors(testCase, contestants, asChannel(response));
    auto timings = measureTimings(contestants);
    timeCalls(contestants);

    auto defaultTail =
        getDefaultTailBlockSize(asChannel(response), testCase.blockSize);
    auto allCorrect = true;

    for (auto index = std::size_t {0}; index < contestants.size(); ++index)
    {
        auto& contestant = *contestants[index];
        auto samplesPerPass = contestant.getSamplesPerPass();
        auto worst = contestant.getCallTimes().getWorstRepeatable()
                     / nanosecondsPerMicrosecond;
        auto isCorrect = errors[index] <= largestAcceptedError;
        auto isDefault =
            contestant.tailBlockSize > 0 && contestant.tailBlockSize == defaultTail;

        std::printf("| %4d | %4d | %6d | %-9s | %5d%s | %8.2f | %8.2f | %8.2f "
                    "| %6.2f | %8.2f | %.1e |%s\n",
                    testCase.blockSize,
                    testCase.callSize,
                    testCase.responseSize,
                    contestant.name,
                    contestant.tailBlockSize,
                    isDefault ? "*" : " ",
                    timings[index].median / samplesPerPass,
                    timings[index].minimum / samplesPerPass,
                    worst,
                    100.0 * worst / (testCase.callSize * microsecondsPerSample),
                    contestant.getCallTimes().getWorstSeen()
                        / nanosecondsPerMicrosecond,
                    errors[index],
                    isCorrect ? "" : " WRONG OUTPUT");
        allCorrect &= isCorrect;
    }

    std::fflush(stdout);
    return allCorrect;
}
} // namespace

bool runTwoStageCases()
{
    struct Sizes
    {
        int blockSize;
        int callSize;
    };

    constexpr Sizes sizes[] = {{32, 32},
                               {64, 64},
                               {128, 128},
                               {256, 256},
                               {512, 512},
                               {128, 32},
                               {512, 64},
                               {512, 100}};

    auto allCorrect = true;
    printTwoStageHeader();

    for (auto [blockSize, callSize]: sizes)
        for (auto responseSize: {6000, 48000, 240000})
            allCorrect &= runTwoStageCase({blockSize, callSize, responseSize});

    return allCorrect;
}

} // namespace ConvolutionBench
