#pragma once

#include "../Common/Common.h"

#include <algorithm>

namespace MakeASound
{

// Normalized; a step when rampSamples is 0, else a line that may end past the block.
struct ParameterChange
{
    // `sample` must not lie before sampleOffset.
    float valueAt(int sample) const noexcept;

    int index = 0;
    int sampleOffset = 0;
    float value = 0.f;
    int rampSamples = 0;
    float previousValue = 0.f;
};

// Reserved ahead of the block; never grown on the audio thread.
struct ParameterChanges : Vector<ParameterChange>
{
    // Stable and allocation-free.
    void sortByOffset() noexcept;

    // From a sorted list; `fallback` when no change is for `index`.
    float valueAt(int index, int sample, float fallback) const noexcept;

    // The next change for the same parameter, or -1.
    int nextFor(int position) const noexcept;

    // From a sorted list. `last` < `first` when a later change supersedes it.
    void spanOf(int position, int numSamples, int& first, int& last) const noexcept;

    // visit(position, offset, value, isLast), every `rampStep` samples along a
    // ramp. In time order within a change only; superseded changes are skipped.
    template <typename Visit>
    void forEachStep(int numSamples, int rampStep, Visit&& visit) const
    {
        auto stride = rampStep > 0 ? rampStep : 1;

        for (auto position = 0; position < size(); ++position)
        {
            auto first = 0;
            auto last = 0;
            spanOf(position, numSamples, first, last);

            if (last < first)
                continue;

            const auto& change = (*this)[position];

            if (change.rampSamples <= 0)
            {
                visit(position, first, change.value, true);
                continue;
            }

            auto valueHeldUntilStart = [&change](int sample) noexcept
            { return change.valueAt(std::max(sample, change.sampleOffset)); };

            for (auto sample = first; sample < last; sample += stride)
                visit(position, sample, valueHeldUntilStart(sample), false);

            visit(position, last, valueHeldUntilStart(last), true);
        }
    }

    // visit(start, length) over [0, numSamples), split at each change and every
    // `rampStep` samples while a ramp runs.
    template <typename Visit>
    void forEachSegment(int numSamples, int rampStep, Visit&& visit) const
    {
        auto stride = rampStep > 0 ? rampStep : 1;
        auto next = 0;
        auto rampsUntil = 0;
        auto start = 0;

        while (start < numSamples)
        {
            while (next < size() && (*this)[next].sampleOffset <= start)
            {
                const auto& change = (*this)[next];

                if (change.rampSamples > 0)
                    rampsUntil = std::max(rampsUntil,
                                          change.sampleOffset + change.rampSamples);
                ++next;
            }

            auto end = numSamples;

            if (next < size())
                end = std::min(end, (*this)[next].sampleOffset);

            if (start < rampsUntil)
                end = std::min({end, start + stride, rampsUntil});

            visit(start, end - start);
            start = end;
        }
    }
};

} // namespace MakeASound
