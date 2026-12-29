#include "Playback.h"

#include <cmath>
#include <limits>

namespace ConvolutionBench
{

ConstChannel asChannel(const std::vector<float>& samples) noexcept
{
    return {samples.data(), static_cast<int>(samples.size())};
}

Channel asChannel(std::vector<float>& samples) noexcept
{
    return {samples.data(), static_cast<int>(samples.size())};
}

double convolveDirectly(ConstChannel input, ConstChannel response, int position)
{
    auto sum = 0.0;
    auto numTerms = std::min(response.size(), position + 1);

    for (auto index = 0; index < numTerms; ++index)
        sum += static_cast<double>(response[index]) * input[position - index];

    return sum;
}

double getPeak(ConstChannel samples) noexcept
{
    auto peak = 0.0;

    for (auto sample: samples)
        peak = std::max(peak, std::abs(static_cast<double>(sample)));

    return peak;
}

double getLargestDifference(ConstChannel a, ConstChannel b) noexcept
{
    auto largest = 0.0;

    for (auto index = 0; index < a.size(); ++index)
        largest =
            std::max(largest, std::abs(static_cast<double>(a[index]) - b[index]));

    return largest;
}

CallTimes::CallTimes(int callsPerPass)
    : quickest(static_cast<std::size_t>(callsPerPass),
               std::numeric_limits<double>::max())
{
}

void CallTimes::add(int call, double nanoseconds) noexcept
{
    auto& best = quickest[static_cast<std::size_t>(call)];
    best = std::min(best, nanoseconds);
    slowest = std::max(slowest, nanoseconds);
}

double CallTimes::getWorstRepeatable() const noexcept
{
    return *std::max_element(quickest.begin(), quickest.end());
}

} // namespace ConvolutionBench
