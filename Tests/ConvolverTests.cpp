#include <MakeASound/DSP/MakeASoundDSP.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <random>
#include <utility>
#include <vector>

namespace ConvolverTests
{
using namespace nano;

using MakeASound::Channel;
using MakeASound::ConstChannel;
using MakeASound::DSP::Convolver;
using MakeASound::DSP::ConvolverLatency;
using MakeASound::DSP::PartitionedImpulseResponse;
using MakeASound::DSP::TwoStageConvolver;
using MakeASound::DSP::TwoStageImpulseResponse;
using MakeASound::DSP::Detail::PartitionLength;

namespace
{
using Signal = std::vector<float>;
using CallLengths = std::vector<int>;

constexpr auto signalLength = 5000;
constexpr auto longResponseLength = 3001;
constexpr auto marker = 7.f;

// Relative to the largest expected sample.
constexpr auto tolerance = 2.0e-6;

constexpr auto latencyModes = {ConvolverLatency::Zero, ConvolverLatency::OneBlock};

constexpr auto partitionLengths = {PartitionLength::OneBlock,
                                   PartitionLength::ThreeBlocks};

template <typename Action>
void forEachVariant(Action action)
{
    for (auto partitionLength: partitionLengths)
        for (auto mode: latencyModes)
            action(partitionLength, mode);
}

Signal makeSignal(int size, float value = 0.f)
{
    return Signal(static_cast<std::size_t>(size), value);
}

Signal makeNoise(int size, unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto signal = makeSignal(size);

    for (auto& sample: signal)
        sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return signal;
}

int getSize(const Signal& signal)
{
    return static_cast<int>(signal.size());
}

Convolver::ResponsePtr makeResponse(const Signal& samples, int blockSize)
{
    return std::make_shared<const PartitionedImpulseResponse>(samples, blockSize);
}

Convolver::ResponsePtr makeResponse(const Signal& samples,
                                    int blockSize,
                                    PartitionLength partitionLength)
{
    return std::make_shared<const PartitionedImpulseResponse>(
        samples, blockSize, partitionLength);
}

std::vector<double> convolveDirectly(const Signal& signal, const Signal& response)
{
    auto result = std::vector<double>(signal.size());

    for (auto tap = std::size_t {0}; tap < response.size(); ++tap)
        for (auto n = tap; n < signal.size(); ++n)
            result[n] += static_cast<double>(response[tap]) * signal[n - tap];

    return result;
}

CallLengths makeEqualCalls(int length)
{
    auto numCalls = (signalLength + length - 1) / length;
    return CallLengths(static_cast<std::size_t>(numCalls), length);
}

CallLengths makeVaryingCalls(int blockSize, unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto longest = static_cast<unsigned>(3 * blockSize + 1);
    auto lengths = CallLengths {0, 1, blockSize, 3 * blockSize + 1};

    for (auto total = 0; total < signalLength; total += lengths.back())
        lengths.push_back(static_cast<int>(generator() % (longest + 1)));

    return lengths;
}

template <typename AnyConvolver>
void processInPlace(AnyConvolver& convolver,
                    Signal& samples,
                    const CallLengths& calls)
{
    auto remaining = Channel {samples};

    for (auto length: calls)
    {
        auto block = remaining.first(std::min(length, remaining.size()));
        convolver.process(block, block);
        remaining = remaining.subspan(block.size());
    }

    check(remaining.empty());
}

template <typename AnyConvolver>
Signal
    convolve(AnyConvolver& convolver, const Signal& signal, const CallLengths& calls)
{
    auto output = makeSignal(getSize(signal), marker);
    auto source = ConstChannel {signal};
    auto target = Channel {output};

    for (auto length: calls)
    {
        auto count = std::min(length, source.size());
        convolver.process(source.first(count), target.first(count));
        source = source.subspan(count);
        target = target.subspan(count);
    }

    check(source.empty());
    return output;
}

double getError(const Signal& output, const std::vector<double>& exact, int latency)
{
    auto peak = 0.0;
    auto error = 0.0;

    for (auto n = 0; n < getSize(output); ++n)
    {
        auto source = n - latency;
        auto expected = source < 0 ? 0.0 : exact[static_cast<std::size_t>(source)];
        auto sample = static_cast<double>(output[static_cast<std::size_t>(n)]);

        peak = std::max(peak, std::abs(expected));
        error = std::max(error, std::abs(sample - expected));
    }

    return error / peak;
}

void checkMatchesDirectConvolution(int maxBlockSize)
{
    auto blockSize = makeResponse({1.f}, maxBlockSize)->getBlockSize();
    auto signal = makeNoise(signalLength, 1);

    for (auto length: {1,
                       blockSize - 1,
                       blockSize,
                       blockSize + 1,
                       3 * blockSize - 1,
                       3 * blockSize,
                       3 * blockSize + 1,
                       6 * blockSize,
                       6 * blockSize + 1,
                       longResponseLength})
    {
        auto samples = makeNoise(length, 2);
        auto exact = convolveDirectly(signal, samples);

        forEachVariant(
            [&](PartitionLength partitionLength, ConvolverLatency mode)
            {
                auto response = makeResponse(samples, maxBlockSize, partitionLength);

                for (auto& calls: {makeEqualCalls(maxBlockSize),
                                   makeVaryingCalls(blockSize, 3),
                                   makeVaryingCalls(blockSize, 4)})
                {
                    auto convolver = Convolver {response, mode};
                    auto output = convolve(convolver, signal, calls);
                    auto error = getError(output, exact, convolver.getLatency());

                    check(error < tolerance);
                }
            });
    }
}

auto tBlockSize = test("Convolver/blockSizeIsRoundedUpToAPowerOfTwo") = []
{
    for (auto partitionLength: partitionLengths)
    {
        auto getBlockSize = [&](int maxBlockSize)
        {
            return makeResponse({1.f}, maxBlockSize, partitionLength)
                ->getBlockSize();
        };

        check(getBlockSize(100) == 128);
        check(getBlockSize(128) == 128);
        check(getBlockSize(129) == 256);
    }
};

auto tPartitions = test("Convolver/partitionsCoverTheResponseExactly") = []
{
    for (auto partitionLength: partitionLengths)
    {
        auto numBlocks = static_cast<int>(partitionLength);
        auto partitionSize = numBlocks * 128;

        auto countPartitions = [&](int length)
        {
            auto samples = makeSignal(length, 1.f);
            auto response = makeResponse(samples, 128, partitionLength);

            check(response->getBlocksPerPartition() == numBlocks);
            check(response->getPartitionSize() == partitionSize);
            check(response->getFFTSize() == partitionSize + 128);
            return response->getNumPartitions();
        };

        check(countPartitions(1) == 1);
        check(countPartitions(partitionSize - 1) == 1);
        check(countPartitions(partitionSize) == 1);
        check(countPartitions(partitionSize + 1) == 2);
        check(countPartitions(2 * partitionSize) == 2);
        check(countPartitions(2 * partitionSize + 1) == 3);
    }
};

auto tPartitionLength = test("Convolver/longResponsesGetLongerPartitions") = []
{
    struct Limit
    {
        int blockSize;
        int mostOneBlockPartitions;
    };

    auto getBlocksPerPartition = [](int length, int maxBlockSize)
    {
        return makeResponse(makeSignal(length, 1.f), maxBlockSize)
            ->getBlocksPerPartition();
    };

    for (auto blockSize: {1, 2, 4, 8})
        check(getBlocksPerPartition(1, blockSize) == 3);

    for (auto [blockSize, limit]: {Limit {16, 6},
                                   Limit {32, 12},
                                   Limit {64, 18},
                                   Limit {128, 24},
                                   Limit {512, 36},
                                   Limit {2048, 48}})
    {
        auto longest = limit * blockSize;

        for (auto maxBlockSize: {blockSize, blockSize - 1})
        {
            check(getBlocksPerPartition(1, maxBlockSize) == 1);
            check(getBlocksPerPartition(longest, maxBlockSize) == 1);
            check(getBlocksPerPartition(longest + 1, maxBlockSize) == 3);
        }
    }
};

auto tBlocksOf1 = test("Convolver/matchesDirectConvolution/blocksOf1") = []
{ checkMatchesDirectConvolution(1); };

auto tBlocksOf32 = test("Convolver/matchesDirectConvolution/blocksOf32") = []
{ checkMatchesDirectConvolution(32); };

auto tBlocksOf100 = test("Convolver/matchesDirectConvolution/blocksOf100") = []
{ checkMatchesDirectConvolution(100); };

auto tBlocksOf128 = test("Convolver/matchesDirectConvolution/blocksOf128") = []
{ checkMatchesDirectConvolution(128); };

auto tBlocksOf512 = test("Convolver/matchesDirectConvolution/blocksOf512") = []
{ checkMatchesDirectConvolution(512); };

auto tInPlace = test("Convolver/inPlaceMatchesSeparateBuffers") = []
{
    auto signal = makeNoise(signalLength, 5);
    auto calls = makeVaryingCalls(128, 7);

    forEachVariant(
        [&](PartitionLength partitionLength, ConvolverLatency mode)
        {
            auto response = makeResponse(makeNoise(1000, 6), 128, partitionLength);
            auto separate = Convolver {response, mode};
            auto inPlace = Convolver {response, mode};
            auto samples = signal;

            processInPlace(inPlace, samples, calls);
            check(samples == convolve(separate, signal, calls));
        });
};

auto tLatency = test("Convolver/delaysAnImpulseByExactlyItsLatency") = []
{
    constexpr auto impulsePosition = 37;

    auto signal = makeSignal(signalLength);
    signal[impulsePosition] = 1.f;

    forEachVariant(
        [&](PartitionLength partitionLength, ConvolverLatency mode)
        {
            auto response = makeResponse({1.f}, 100, partitionLength);
            auto convolver = Convolver {response, mode};
            auto isDelayed = mode == ConvolverLatency::OneBlock;
            check(convolver.getLatency() == (isDelayed ? 128 : 0));

            auto output = convolve(convolver, signal, makeEqualCalls(33));
            auto peak = std::max_element(output.begin(), output.end());

            check(peak - output.begin() == impulsePosition + convolver.getLatency());
            check(std::abs(*peak - 1.f) < tolerance);
        });
};

auto tReset = test("Convolver/resetMatchesAFreshInstance") = []
{
    auto signal = makeNoise(signalLength, 9);
    auto calls = makeVaryingCalls(128, 10);

    forEachVariant(
        [&](PartitionLength partitionLength, ConvolverLatency mode)
        {
            auto response = makeResponse(makeNoise(1000, 8), 128, partitionLength);

            for (auto numBlocksBefore: {39, 40, 41})
            {
                auto fresh = Convolver {response, mode};
                auto used = Convolver {response, mode};
                auto earlier = makeNoise(numBlocksBefore * 128 + 77, 11);

                convolve(used, earlier, {getSize(earlier)});
                used.reset();

                check(convolve(used, signal, calls)
                      == convolve(fresh, signal, calls));
            }
        });
};

void checkSharingConvolversAreIndependent(PartitionLength partitionLength)
{
    constexpr auto blockSize = 50;

    auto samples = makeNoise(1000, 12);
    auto response = makeResponse(samples, 64, partitionLength);
    auto firstSignal = makeNoise(signalLength, 13);
    auto secondSignal = makeNoise(signalLength, 14);
    auto firstOutput = makeSignal(signalLength);
    auto secondOutput = makeSignal(signalLength);

    auto first = Convolver {response};
    auto second = Convolver {response, ConvolverLatency::OneBlock};
    response.reset();

    for (auto start = 0; start < signalLength; start += blockSize)
    {
        first.process(ConstChannel {firstSignal}.subspan(start, blockSize),
                      Channel {firstOutput}.subspan(start, blockSize));
        second.process(ConstChannel {secondSignal}.subspan(start, blockSize),
                       Channel {secondOutput}.subspan(start, blockSize));
    }

    check(getError(firstOutput, convolveDirectly(firstSignal, samples), 0)
          < tolerance);
    check(getError(secondOutput,
                   convolveDirectly(secondSignal, samples),
                   second.getLatency())
          < tolerance);
}

auto tShared = test("Convolver/convolversSharingAResponseAreIndependent") = []
{
    for (auto partitionLength: partitionLengths)
        checkSharingConvolversAreIndependent(partitionLength);
};

void checkMovingCarriesTheStream(PartitionLength partitionLength,
                                 ConvolverLatency mode)
{
    constexpr auto beforeMove = 777;

    auto samples = makeNoise(1000, 16);
    auto signal = makeNoise(signalLength, 17);
    auto exact = convolveDirectly(signal, samples);

    auto original = PartitionedImpulseResponse {samples, 64, partitionLength};
    auto response =
        std::make_shared<const PartitionedImpulseResponse>(std::move(original));
    check(original.isEmpty());
    check(original.getNumPartitions() == 0);

    auto output = makeSignal(signalLength, marker);
    auto input = ConstChannel {signal};
    auto target = Channel {output};

    auto source = Convolver {response, mode};
    source.process(input.first(beforeMove), target.first(beforeMove));

    auto constructed = Convolver {std::move(source)};
    constructed.process(input.subspan(beforeMove, beforeMove),
                        target.subspan(beforeMove, beforeMove));

    auto assigned = Convolver {makeResponse({1.f}, 16)};
    assigned = std::move(constructed);
    assigned.process(input.subspan(2 * beforeMove), target.subspan(2 * beforeMove));

    check(getError(output, exact, assigned.getLatency()) < tolerance);

    for (auto* moved: {&source, &constructed})
    {
        auto silent = makeSignal(100, marker);
        moved->process(input.first(100), silent);
        check(silent == makeSignal(100));
    }
}

auto tMove = test("Convolver/movingCarriesTheStreamAndTheResponse") = []
{ forEachVariant(checkMovingCarriesTheStream); };

void checkIsSilent(const Convolver::ResponsePtr& response)
{
    auto signal = makeNoise(signalLength, 15);

    for (auto mode: latencyModes)
    {
        auto convolver = Convolver {response, mode};
        convolver.reset();

        check(convolve(convolver, signal, makeEqualCalls(100))
              == makeSignal(signalLength));
    }
}

auto tSilentResponses = test("Convolver/unusableResponsesAreSilent") = []
{
    constexpr auto largestInt = std::numeric_limits<int>::max();

    checkIsSilent(nullptr);
    checkIsSilent(makeResponse({}, 128));

    for (auto blockSize: {-1, 0, largestInt})
    {
        checkIsSilent(makeResponse({1.f}, blockSize));

        for (auto partitionLength: partitionLengths)
            checkIsSilent(makeResponse({1.f}, blockSize, partitionLength));
    }
};

auto tSizeMismatch = test("Convolver/sizeMismatchIsSilent") = []
{
    auto convolver = Convolver {makeResponse({1.f}, 32)};
    auto input = makeSignal(32, 1.f);
    auto output = makeSignal(31, marker);

    convolver.process(input, output);
    check(output == makeSignal(31));
};

struct StageSizes
{
    int head;
    int tail;
};

constexpr auto stageSizes = {StageSizes {1, 16},
                             StageSizes {32, 32},
                             StageSizes {32, 256},
                             StageSizes {100, 1000},
                             StageSizes {128, 128},
                             StageSizes {128, 512},
                             StageSizes {64, 2048}};

TwoStageConvolver::ResponsePtr makeTwoStageResponse(const Signal& samples,
                                                    StageSizes sizes)
{
    return std::make_shared<const TwoStageImpulseResponse>(
        samples, sizes.head, sizes.tail);
}

void checkTwoStagesMatchDirectConvolution(StageSizes sizes)
{
    auto headSize = makeResponse({1.f}, sizes.head)->getBlockSize();
    auto tailSize = makeResponse({1.f}, sizes.tail)->getBlockSize();
    auto signal = makeNoise(signalLength, 20);

    for (auto length: {1,
                       tailSize - 1,
                       tailSize,
                       tailSize + 1,
                       2 * tailSize,
                       2 * tailSize + 1,
                       longResponseLength})
    {
        auto samples = makeNoise(length, 21);
        auto exact = convolveDirectly(signal, samples);
        auto response = makeTwoStageResponse(samples, sizes);

        for (auto& calls: {makeEqualCalls(1),
                           makeEqualCalls(32),
                           makeEqualCalls(100),
                           makeEqualCalls(headSize),
                           makeEqualCalls(tailSize + 1),
                           makeEqualCalls(signalLength),
                           makeVaryingCalls(headSize, 22),
                           makeVaryingCalls(tailSize, 23)})
        {
            auto convolver = TwoStageConvolver {response};
            check(convolver.getLatency() == 0);

            auto output = convolve(convolver, signal, calls);
            check(getError(output, exact, 0) < tolerance);
        }
    }
}

auto tTwoStageSplit = test("TwoStageConvolver/headHoldsOneBlockOfTheTail") = []
{
    auto samples = makeSignal(longResponseLength, 1.f);
    auto response = makeTwoStageResponse(samples, {100, 1000});

    check(response->getHead()->getBlockSize() == 128);
    check(response->getHead()->getNumPartitions() == 8);
    check(response->getTail()->getBlockSize() == 1024);
    check(response->getTail()->getNumPartitions() == 2);

    check(makeTwoStageResponse(makeSignal(1024, 1.f), {100, 1000})->getTail()
          == nullptr);
    check(makeTwoStageResponse(makeSignal(1025, 1.f), {100, 1000})->getTail()
          != nullptr);
};

auto tTwoStageTailSize = test("TwoStageConvolver/tailBlocksAreNoShorter") = []
{
    auto samples = makeSignal(longResponseLength, 1.f);

    for (auto tail: {-1, 0, 1, 100, 128})
    {
        auto response = makeTwoStageResponse(samples, {100, tail});
        check(response->getTail()->getBlockSize() == 128);
    }
};

auto tTwoStageChosenTailSize =
    test("TwoStageConvolver/chosenTailBlocksGrowWithTheResponse") = []
{
    struct Choice
    {
        int blockSize;
        int responseLength;
        int tailBlockSize;
    };

    for (auto [blockSize, responseLength, tailBlockSize]:
         {Choice {32, 65, 64},
          Choice {32, 511, 64},
          Choice {32, 512, 128},
          Choice {32, 2047, 128},
          Choice {32, 2048, 256},
          Choice {100, 48000, 2048},
          Choice {512, 48000, 4096},
          Choice {32, 240000, 1024}})
    {
        auto samples = makeSignal(responseLength, 1.f);
        auto response = TwoStageImpulseResponse {samples, blockSize};
        check(response.getTail()->getBlockSize() == tailBlockSize);
    }

    auto samples = makeSignal(64, 1.f);
    auto headOnly = TwoStageImpulseResponse {samples, 32};
    check(headOnly.getTail() == nullptr);

    auto oversized =
        TwoStageImpulseResponse {samples, std::numeric_limits<int>::max()};
    check(oversized.isEmpty());
};

auto tTwoStages = test("TwoStageConvolver/matchesDirectConvolution") = []
{
    for (auto sizes: stageSizes)
        checkTwoStagesMatchDirectConvolution(sizes);
};

auto tTwoStageDefault =
    test("TwoStageConvolver/matchesDirectConvolution/chosenTailSize") = []
{
    auto signal = makeNoise(signalLength, 24);
    auto samples = makeNoise(longResponseLength, 25);
    auto exact = convolveDirectly(signal, samples);

    for (auto blockSize: {1, 32, 100, 512})
    {
        auto convolver = TwoStageConvolver {
            std::make_shared<const TwoStageImpulseResponse>(samples, blockSize)};
        auto output = convolve(convolver, signal, makeEqualCalls(blockSize));

        check(getError(output, exact, 0) < tolerance);
    }
};

auto tTwoStageInPlace = test("TwoStageConvolver/inPlaceMatchesSeparateBuffers") = []
{
    auto signal = makeNoise(signalLength, 26);

    for (auto sizes: stageSizes)
    {
        auto calls = makeVaryingCalls(sizes.tail, 27);
        auto response =
            makeTwoStageResponse(makeNoise(longResponseLength, 28), sizes);
        auto separate = TwoStageConvolver {response};
        auto inPlace = TwoStageConvolver {response};
        auto samples = signal;

        processInPlace(inPlace, samples, calls);
        check(samples == convolve(separate, signal, calls));
    }
};

auto tTwoStageReset = test("TwoStageConvolver/resetMatchesAFreshInstance") = []
{
    auto signal = makeNoise(signalLength, 29);
    auto calls = makeVaryingCalls(256, 30);
    auto response =
        makeTwoStageResponse(makeNoise(longResponseLength, 31), {32, 256});

    for (auto numBlocksBefore: {0, 1, 11, 12, 13})
    {
        auto fresh = TwoStageConvolver {response};
        auto used = TwoStageConvolver {response};
        auto earlier = makeNoise(numBlocksBefore * 256 + 77, 32);

        convolve(used, earlier, {getSize(earlier)});
        used.reset();

        check(convolve(used, signal, calls) == convolve(fresh, signal, calls));
    }
};

auto tTwoStageShared =
    test("TwoStageConvolver/convolversSharingAResponseAreIndependent") = []
{
    constexpr auto callLength = 50;

    auto samples = makeNoise(longResponseLength, 33);
    auto response = makeTwoStageResponse(samples, {64, 512});
    auto firstSignal = makeNoise(signalLength, 34);
    auto secondSignal = makeNoise(signalLength, 35);
    auto firstOutput = firstSignal;
    auto secondOutput = secondSignal;

    auto first = TwoStageConvolver {response};
    auto second = TwoStageConvolver {response};
    response.reset();

    for (auto start = 0; start < signalLength; start += callLength)
    {
        auto firstBlock = Channel {firstOutput}.subspan(start, callLength);
        auto secondBlock = Channel {secondOutput}.subspan(start, callLength);

        first.process(firstBlock, firstBlock);
        second.process(secondBlock, secondBlock);
    }

    check(getError(firstOutput, convolveDirectly(firstSignal, samples), 0)
          < tolerance);
    check(getError(secondOutput, convolveDirectly(secondSignal, samples), 0)
          < tolerance);
};

auto tTwoStageMove =
    test("TwoStageConvolver/movingCarriesTheStreamAndTheResponse") = []
{
    constexpr auto beforeMove = 777;

    auto samples = makeNoise(longResponseLength, 36);
    auto signal = makeNoise(signalLength, 37);

    auto original = TwoStageImpulseResponse {samples, 64, 512};
    auto response =
        std::make_shared<const TwoStageImpulseResponse>(std::move(original));
    check(original.isEmpty());

    auto output = makeSignal(signalLength, marker);
    auto input = ConstChannel {signal};
    auto target = Channel {output};

    auto source = TwoStageConvolver {response};
    source.process(input.first(beforeMove), target.first(beforeMove));

    auto constructed = TwoStageConvolver {std::move(source)};
    constructed.process(input.subspan(beforeMove, beforeMove),
                        target.subspan(beforeMove, beforeMove));

    auto assigned = TwoStageConvolver {makeTwoStageResponse({1.f}, {16, 16})};
    assigned = std::move(constructed);
    assigned.process(input.subspan(2 * beforeMove), target.subspan(2 * beforeMove));

    check(getError(output, convolveDirectly(signal, samples), 0) < tolerance);

    for (auto* moved: {&source, &constructed})
    {
        auto silent = makeSignal(1000, marker);
        moved->process(input.first(1000), silent);
        check(silent == makeSignal(1000));
    }
};

void checkTwoStagesAreSilent(const TwoStageConvolver::ResponsePtr& response)
{
    auto convolver = TwoStageConvolver {response};
    convolver.reset();

    check(convolver.getLatency() == 0);
    check(convolve(convolver, makeNoise(signalLength, 38), makeEqualCalls(100))
          == makeSignal(signalLength));
}

auto tTwoStageSilent = test("TwoStageConvolver/unusableResponsesAreSilent") = []
{
    constexpr auto largestInt = std::numeric_limits<int>::max();

    checkTwoStagesAreSilent(nullptr);
    checkTwoStagesAreSilent(makeTwoStageResponse({}, {128, 1024}));

    for (auto blockSize: {std::numeric_limits<int>::min(), -1, 0, largestInt})
    {
        auto samples = makeSignal(longResponseLength, 1.f);
        auto response =
            std::make_shared<const TwoStageImpulseResponse>(samples, blockSize);

        check(response->isEmpty());
        checkTwoStagesAreSilent(response);
        checkTwoStagesAreSilent(makeTwoStageResponse(samples, {blockSize, 256}));
    }
};

auto tTwoStageHugeTail =
    test("TwoStageConvolver/oversizedTailBlocksLeaveTheHeadAlone") = []
{
    auto samples = makeNoise(longResponseLength, 39);
    auto signal = makeNoise(signalLength, 40);
    auto response =
        makeTwoStageResponse(samples, {128, std::numeric_limits<int>::max()});
    check(response->getTail() == nullptr);

    auto convolver = TwoStageConvolver {response};
    auto output = convolve(convolver, signal, makeEqualCalls(128));
    check(getError(output, convolveDirectly(signal, samples), 0) < tolerance);
};

auto tTwoStageMismatch = test("TwoStageConvolver/sizeMismatchIsSilent") = []
{
    auto convolver =
        TwoStageConvolver {makeTwoStageResponse(makeSignal(100, 1.f), {32, 32})};
    auto input = makeSignal(32, 1.f);
    auto output = makeSignal(31, marker);

    convolver.process(input, output);
    check(output == makeSignal(31));
};
} // namespace
} // namespace ConvolverTests
