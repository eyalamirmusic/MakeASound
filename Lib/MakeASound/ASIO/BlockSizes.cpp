#include "BlockSizes.h"

#include <algorithm>
#include <cstdlib>

namespace MakeASound::ASIO
{
namespace
{
constexpr auto powersOfTwo = -1;
constexpr auto maxListedSteps = 64;

void addDoublings(const BufferSizes& sizes, Vector<int>& result)
{
    for (auto size = sizes.minimum; size <= sizes.maximum / 2;)
    {
        size *= 2;
        result.addIfNotThere(size);
    }
}

void addEveryStep(const BufferSizes& sizes, int numSteps, Vector<int>& result)
{
    for (auto step = 1; step <= numSteps; ++step)
        result.addIfNotThere(sizes.minimum + step * sizes.granularity);
}

void addPowersOfTwoOnAStep(const BufferSizes& sizes, Vector<int>& result)
{
    for (auto bit = 0; bit < 31; ++bit)
    {
        auto size = 1 << bit;
        auto inRange = size >= sizes.minimum && size <= sizes.maximum;

        if (inRange && (size - sizes.minimum) % sizes.granularity == 0)
            result.addIfNotThere(size);
    }
}

void addSteps(const BufferSizes& sizes, Vector<int>& result)
{
    auto numSteps = (sizes.maximum - sizes.minimum) / sizes.granularity;

    if (numSteps <= maxListedSteps)
        addEveryStep(sizes, numSteps, result);
    else
        addPowersOfTwoOnAStep(sizes, result);
}
} // namespace

Vector<int> getSupportedBlockSizes(const BufferSizes& sizes)
{
    auto result = Vector<int> {};

    if (sizes.minimum <= 0 || sizes.maximum < sizes.minimum)
    {
        if (sizes.preferred > 0)
            result.add(sizes.preferred);

        return result;
    }

    result.add(sizes.minimum);

    if (sizes.granularity == powersOfTwo)
        addDoublings(sizes, result);
    else if (sizes.granularity > 0)
        addSteps(sizes, result);
    else
        result.addIfNotThere(sizes.maximum);

    if (sizes.preferred >= sizes.minimum && sizes.preferred <= sizes.maximum)
        result.addIfNotThere(sizes.preferred);

    std::sort(result.begin(), result.end());
    return result;
}

int getNearestBlockSize(const BufferSizes& sizes, int requested)
{
    auto candidates = getSupportedBlockSizes(sizes);

    if (candidates.empty())
        return 0;

    auto wanted = requested > 0 ? requested : sizes.preferred;

    if (sizes.minimum > 0 && sizes.granularity > 0 && wanted > sizes.minimum
        && wanted < sizes.maximum)
    {
        auto below = wanted - (wanted - sizes.minimum) % sizes.granularity;
        candidates.add(below);

        if (below <= sizes.maximum - sizes.granularity)
            candidates.add(below + sizes.granularity);
    }

    return *std::min_element(candidates.begin(),
                             candidates.end(),
                             [&](int a, int b)
                             {
                                 auto distanceA = std::abs(a - wanted);
                                 auto distanceB = std::abs(b - wanted);
                                 return distanceA != distanceB
                                            ? distanceA < distanceB
                                            : a > b;
                             });
}

} // namespace MakeASound::ASIO
