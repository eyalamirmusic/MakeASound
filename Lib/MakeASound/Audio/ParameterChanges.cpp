#include "ParameterChanges.h"
#include "../Common/Algorithms.h"

#include <cstdint>

namespace MakeASound
{

float ParameterChange::valueAt(int sample) const noexcept
{
    auto k = sample - sampleOffset;

    if (rampSamples <= 0 || k >= rampSamples)
        return value;

    return previousValue
           + (value - previousValue) * static_cast<float>(k)
                 / static_cast<float>(rampSamples);
}

void ParameterChanges::sortByOffset() noexcept
{
    auto earlier = [](const ParameterChange& a, const ParameterChange& b) noexcept
    { return a.sampleOffset < b.sampleOffset; };

    Algorithms::stableInsertionSort(*this, earlier);
}

float ParameterChanges::valueAt(int index, int sample, float fallback) const noexcept
{
    auto current = static_cast<const ParameterChange*>(nullptr);

    for (const auto& change: *this)
    {
        if (change.index != index)
            continue;

        if (change.sampleOffset > sample)
            return current != nullptr ? current->valueAt(sample)
                                      : change.previousValue;

        current = &change;
    }

    return current != nullptr ? current->valueAt(sample) : fallback;
}

int ParameterChanges::nextFor(int position) const noexcept
{
    if (position < 0 || position >= size())
        return -1;

    auto index = (*this)[position].index;

    for (auto i = position + 1; i < size(); ++i)
        if ((*this)[i].index == index)
            return i;

    return -1;
}

void ParameterChanges::spanOf(int position,
                              int numSamples,
                              int& first,
                              int& last) const noexcept
{
    auto blockEnd = std::max(0, numSamples - 1);
    const auto& change = (*this)[position];
    first = std::clamp(change.sampleOffset, 0, blockEnd);
    last = first;

    // A ramp that ended before the block lands its end value at its first.
    if (change.rampSamples > 0)
    {
        auto end = static_cast<int64_t>(change.sampleOffset) + change.rampSamples;
        last = static_cast<int>(std::clamp<int64_t>(end, first, blockEnd));
    }

    if (auto next = nextFor(position); next >= 0)
        last = std::min(last, std::clamp((*this)[next].sampleOffset, 0, blockEnd) - 1);
}

} // namespace MakeASound
