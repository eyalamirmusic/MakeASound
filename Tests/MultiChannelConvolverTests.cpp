#include <MakeASound/DSP/MakeASoundDSP.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace MultiChannelConvolverTests
{
using namespace nano;

using MakeASound::Buffer;
using MakeASound::ConstChannel;
using MakeASound::DSP::MultiChannelConvolver;

namespace
{
using Exact = std::vector<double>;
using CallLengths = std::vector<int>;

constexpr auto signalLength = 3000;
constexpr auto responseLength = 1501;
constexpr auto maxBlockSize = 64;
constexpr auto marker = 7.f;
constexpr auto tolerance = 2.0e-6;

struct Routing
{
    int responses;
    int inputs;
    int outputs;
};

template <typename Action>
void forEachRouting(Action action)
{
    for (auto responses: {1, 2, 3})
        for (auto inputs: {1, 2, 3})
            for (auto outputs: {1, 2, 4})
                action(Routing {responses, inputs, outputs});
}

Buffer makeNoise(int numChannels, int numSamples, unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto noise = Buffer {numChannels, numSamples};

    for (auto channel: noise)
        for (auto& sample: channel)
            sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return noise;
}

Buffer makeSignal(const Routing& routing)
{
    return makeNoise(routing.inputs, signalLength, 1);
}

MultiChannelConvolver makeConvolver(const Routing& routing)
{
    return {makeNoise(routing.responses, responseLength, 2),
            routing.inputs,
            routing.outputs,
            maxBlockSize};
}

Exact copyExactly(ConstChannel channel)
{
    return {channel.begin(), channel.end()};
}

Exact averageOf(const Buffer& stereo)
{
    auto result = copyExactly(stereo[0]);

    for (auto n = 0; n < stereo.getNumSamples(); ++n)
        result[static_cast<std::size_t>(n)] =
            0.5 * (static_cast<double>(stereo[0][n]) + stereo[1][n]);

    return result;
}

Exact convolveDirectly(const Exact& signal, const Exact& response)
{
    auto result = Exact(signal.size());

    for (auto tap = std::size_t {0}; tap < response.size(); ++tap)
        for (auto n = tap; n < signal.size(); ++n)
            result[n] += response[tap] * signal[n - tap];

    return result;
}

Exact getExactOutput(const Buffer& signal,
                     const Buffer& response,
                     int numOutputs,
                     int output)
{
    auto pick = [&](const Buffer& source)
    {
        if (source.getNumChannels() == 1)
            return copyExactly(source[0]);

        return numOutputs == 1 ? averageOf(source) : copyExactly(source[output]);
    };

    return convolveDirectly(pick(signal), pick(response));
}

CallLengths makeVaryingCalls(unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto lengths = CallLengths {0, 1, maxBlockSize, 10 * maxBlockSize + 1};

    for (auto total = 0; total < signalLength; total += lengths.back())
        lengths.push_back(static_cast<int>(generator() % (3 * maxBlockSize)));

    return lengths;
}

CallLengths makeEqualCalls(int length)
{
    auto numCalls = (signalLength + length - 1) / length;
    return CallLengths(static_cast<std::size_t>(numCalls), length);
}

void processInCalls(MultiChannelConvolver& convolver,
                    Buffer& input,
                    Buffer& output,
                    const CallLengths& calls)
{
    auto start = 0;

    for (auto length: calls)
    {
        auto source = input.getSubBuffer(start, length);
        auto target = output.getSubBuffer(start, length);
        convolver.process(source, target);
        start += source.getNumSamples();
    }

    check(start == input.getNumSamples());
}

Buffer convolve(MultiChannelConvolver& convolver,
                Buffer& input,
                const CallLengths& calls)
{
    auto output = Buffer {convolver.getNumOutputs(), input.getNumSamples()};
    output.fill(marker);
    processInCalls(convolver, input, output, calls);
    return output;
}

double getError(ConstChannel output, const Exact& exact)
{
    auto peak = 0.0;
    auto error = 0.0;

    for (auto n = 0; n < output.size(); ++n)
    {
        auto expected = exact[static_cast<std::size_t>(n)];
        peak = std::max(peak, std::abs(expected));
        error = std::max(error, std::abs(output[n] - expected));
    }

    return error / peak;
}

bool isSilent(ConstChannel channel)
{
    return std::all_of(
        channel.begin(), channel.end(), [](float sample) { return sample == 0.f; });
}

bool isSilent(const Buffer& buffer)
{
    return std::all_of(buffer.begin(),
                       buffer.end(),
                       [](ConstChannel channel) { return isSilent(channel); });
}

bool areEqual(ConstChannel a, ConstChannel b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

bool areEqual(const Buffer& a, const Buffer& b)
{
    if (a.getNumChannels() != b.getNumChannels())
        return false;

    for (auto channel = 0; channel < a.getNumChannels(); ++channel)
        if (!areEqual(a[channel], b[channel]))
            return false;

    return true;
}

void checkMatchesDirectConvolution(const CallLengths& calls)
{
    forEachRouting(
        [&](const Routing& routing)
        {
            auto signal = makeSignal(routing);
            auto response = makeNoise(routing.responses, responseLength, 2);
            auto convolver = makeConvolver(routing);
            auto output = convolve(convolver, signal, calls);

            for (auto channel = 0; channel < routing.outputs; ++channel)
            {
                if (channel >= 2)
                {
                    check(isSilent(output[channel]));
                    continue;
                }

                auto exact =
                    getExactOutput(signal, response, routing.outputs, channel);
                check(getError(output[channel], exact) < tolerance);
            }
        });
}

auto tShape = test("MultiChannelConvolver/reportsItsShape") = []
{
    auto convolver = makeConvolver({2, 1, 2});

    check(convolver.getNumInputs() == 1);
    check(convolver.getNumOutputs() == 2);
    check(convolver.getLengthInSamples() == responseLength);
    check(!convolver.isEmpty());
};

auto tFullBlocks =
    test("MultiChannelConvolver/matchesDirectConvolution/fullBlocks") = []
{ checkMatchesDirectConvolution(makeEqualCalls(maxBlockSize)); };

auto tVaryingBlocks =
    test("MultiChannelConvolver/matchesDirectConvolution/varyingBlocks") = []
{ checkMatchesDirectConvolution(makeVaryingCalls(3)); };

auto tOversizedBlock =
    test("MultiChannelConvolver/matchesDirectConvolution/oneOversizedBlock") = []
{ checkMatchesDirectConvolution({signalLength}); };

auto tInPlace = test("MultiChannelConvolver/inPlaceMatchesSeparateBuffers") = []
{
    auto calls = makeVaryingCalls(4);

    forEachRouting(
        [&](const Routing& routing)
        {
            auto signal = makeSignal(routing);
            auto separate = makeConvolver(routing);
            auto expected = convolve(separate, signal, calls);

            auto numChannels = std::max(routing.inputs, routing.outputs);
            auto shared = Buffer {numChannels, signalLength};
            shared.fill(marker);
            shared.copyFrom(signal);

            auto input = shared.getChannelSubset(0, routing.inputs);
            auto output = shared.getChannelSubset(0, routing.outputs);
            auto inPlace = makeConvolver(routing);
            processInCalls(inPlace, input, output, calls);

            check(areEqual(output, expected));
        });
};

auto tReset = test("MultiChannelConvolver/resetMatchesAFreshInstance") = []
{
    auto calls = makeVaryingCalls(5);

    forEachRouting(
        [&](const Routing& routing)
        {
            auto signal = makeSignal(routing);
            auto earlier = makeNoise(routing.inputs, 777, 6);
            auto fresh = makeConvolver(routing);
            auto used = makeConvolver(routing);

            convolve(used, earlier, {earlier.getNumSamples()});
            used.reset();

            check(areEqual(convolve(used, signal, calls),
                           convolve(fresh, signal, calls)));
        });
};

auto tEmpty = test("MultiChannelConvolver/emptyResponsesAreSilent") = []
{
    for (auto numResponses: {0, 1, 2})
        for (auto numInputs: {1, 2})
            for (auto numOutputs: {1, 2, 3})
            {
                auto response = Buffer {numResponses, 0};
                auto convolver = MultiChannelConvolver {
                    response, numInputs, numOutputs, maxBlockSize};
                auto signal = makeNoise(numInputs, signalLength, 7);

                convolver.reset();

                check(convolver.isEmpty());
                check(convolver.getLengthInSamples() == 0);
                check(isSilent(convolve(convolver, signal, {signalLength})));
            }
};

auto tMismatch = test("MultiChannelConvolver/mismatchedBuffersAreSilent") = []
{
    auto convolver = makeConvolver({2, 2, 2});

    auto checkIsSilent = [&](int numInputs, int numOutputs, int numOutputSamples)
    {
        auto input = makeNoise(numInputs, 100, 8);
        auto output = makeNoise(numOutputs, numOutputSamples, 9);
        convolver.process(input, output);
        check(isSilent(output));
    };

    checkIsSilent(2, 2, 99);
    checkIsSilent(2, 2, 101);
    checkIsSilent(1, 2, 100);
    checkIsSilent(2, 1, 100);
};
} // namespace
} // namespace MultiChannelConvolverTests
