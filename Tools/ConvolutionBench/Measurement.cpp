#include "Measurement.h"

#include <atomic>

namespace ConvolutionBench
{
namespace
{
constexpr auto numRepetitions = 16;
constexpr auto repetitionNanoseconds = 8.0e6;

double timePasses(const Pass& pass, int numPasses)
{
    auto start = Clock::now();

    for (auto index = 0; index < numPasses; ++index)
        pass();

    return getNanosecondsSince(start);
}

int countPassesPerRepetition(const Pass& pass)
{
    auto numPasses = 1;

    while (timePasses(pass, numPasses) < repetitionNanoseconds)
        numPasses *= 2;

    return numPasses;
}
} // namespace

void consume(float value) noexcept
{
    static auto sink = std::atomic {0.f};
    sink.store(value);
}

Timing::Timing(std::vector<double> samples)
{
    std::sort(samples.begin(), samples.end());

    auto middle = samples.size() / 2;
    minimum = samples.front();
    median = samples.size() % 2 == 0 ? (samples[middle - 1] + samples[middle]) / 2.0
                                     : samples[middle];
}

Timing measure(const Pass& pass)
{
    return measureInTurns({pass}).front();
}

std::vector<Timing> measureInTurns(const std::vector<Pass>& passes)
{
    auto count = passes.size();
    auto numPasses = std::vector<int> {};
    auto times = std::vector<std::vector<double>>(count);

    for (auto& pass: passes)
        numPasses.push_back(countPassesPerRepetition(pass));

    for (auto repetition = 0; repetition < numRepetitions; ++repetition)
    {
        for (auto turn = std::size_t {0}; turn < count; ++turn)
        {
            auto rotated = (turn + static_cast<std::size_t>(repetition)) % count;
            auto index = repetition % 2 == 0 ? rotated : count - 1 - rotated;

            times[index].push_back(timePasses(passes[index], numPasses[index])
                                   / numPasses[index]);
        }
    }

    auto timings = std::vector<Timing> {};

    for (auto& samples: times)
        timings.emplace_back(std::move(samples));

    return timings;
}

} // namespace ConvolutionBench
