#pragma once

#include "Measurement.h"
#include "Noise.h"

#include <MakeASound/DSP/MakeASoundDSP.h>

#include <vector>

namespace ConvolutionBench
{

using MakeASound::Channel;
using MakeASound::ConstChannel;

constexpr auto inputSeed = 1u;
constexpr auto responseSeed = 2u;

// Relative to the output's peak.
constexpr auto largestAcceptedError = 1.0e-5;

constexpr auto nanosecondsPerMicrosecond = 1000.0;

ConstChannel asChannel(const std::vector<float>& samples) noexcept;
Channel asChannel(std::vector<float>& samples) noexcept;

double convolveDirectly(ConstChannel input, ConstChannel response, int position);
double getPeak(ConstChannel samples) noexcept;
double getLargestDifference(ConstChannel a, ConstChannel b) noexcept;

// The input holds a whole number of calls.
template <typename Engine>
std::vector<float>
    convolveInCalls(Engine& engine, const std::vector<float>& input, int callSize)
{
    auto output = std::vector<float>(input.size());
    auto source = asChannel(input);
    auto target = asChannel(output);

    for (auto start = 0; start < source.size(); start += callSize)
        engine.process(source.subspan(start, callSize),
                       target.subspan(start, callSize));

    return output;
}

class CallTimes
{
public:
    explicit CallTimes(int callsPerPass);

    void add(int call, double nanoseconds) noexcept;

    // The costliest call of a pass, each call taken at its quickest over the
    // passes, which leaves out interruptions by the system.
    double getWorstRepeatable() const noexcept;

    double getWorstSeen() const noexcept { return slowest; }

private:
    std::vector<double> quickest;
    double slowest = 0.0;
};

// One pass is callsPerPass calls of callSize samples of noise.
template <typename Engine>
class Player
{
public:
    Player(Engine& engineToUse, int callSizeToUse, int callsPerPassToUse)
        : engine(engineToUse)
        , callSize(callSizeToUse)
        , callsPerPass(callsPerPassToUse)
        , input(makeNoise(callsInInput * callSize, inputSeed))
        , output(static_cast<std::size_t>(callSize))
    {
    }

    void operator()() noexcept
    {
        for (auto call = 0; call < callsPerPass; ++call)
            processCall(call);

        consume(output.back());
    }

    void timeEachCall(CallTimes& times) noexcept
    {
        for (auto call = 0; call < callsPerPass; ++call)
        {
            auto start = Clock::now();
            processCall(call);
            times.add(call, getNanosecondsSince(start));
        }

        consume(output.back());
    }

private:
    static constexpr auto callsInInput = 8;

    void processCall(int call) noexcept
    {
        auto* source = input.data() + (call % callsInInput) * callSize;
        engine.process({source, callSize}, asChannel(output));
    }

    Engine& engine;
    int callSize;
    int callsPerPass;
    std::vector<float> input;
    std::vector<float> output;
};

} // namespace ConvolutionBench
