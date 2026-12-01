#pragma once

#include "../Common/Common.h"

#include <algorithm>

namespace MakeASound
{

// One host automation point, by the parameter's index in the plugin's list. A
// step when rampSamples is 0; otherwise a line whose sample sampleOffset + k
// (0 <= k <= rampSamples) holds previousValue + (value - previousValue) * k /
// rampSamples, so it may end past the block. Values are normalized.
struct ParameterChange
{
    // Its value at `sample`, which must not lie before sampleOffset.
    float valueAt(int sample) const noexcept;

    int index = 0;
    int sampleOffset = 0;
    float value = 0.f;
    int rampSamples = 0;
    float previousValue = 0.f;
};

// A block's automation, sorted by offset, each change carrying both its ends.
// Reserved ahead of the block and never grown on the audio thread.
//
// Two walks split it for code that cannot follow a ramp sample by sample, both
// allocation-free: forEachSegment() for a plugin's own process (sub-blocks over
// which it reads its parameters once), forEachStep() for a host feeding a plugin
// whose format has no ramps (CLAP). Both clamp offsets into the block.
struct ParameterChanges : Vector<ParameterChange>
{
    // Stable and allocation-free, as MIDI::Buffer::sortByOffset().
    void sortByOffset() noexcept;

    // Parameter `index` at `sample`, from a sorted list: `fallback` when no
    // change is for it.
    float valueAt(int index, int sample, float fallback) const noexcept;

    // The position of the next change after `position` for the same parameter,
    // or -1.
    int nextFor(int position) const noexcept;

    // The first and last samples of a block of `numSamples` that the change at
    // `position` sets, from a sorted list: its offset clamped into the block,
    // and the end of its ramp (its offset, for a step) held short of the next
    // change of its parameter and of the block's end. `last` < `first` when a
    // later change at the same sample supersedes it.
    void spanOf(int position, int numSamples, int& first, int& last) const noexcept;

    // The changes as steps, change by change in list order:
    // visit(position, offset, value, isLast) once for a step, and for a ramp at
    // its first sample, every `rampStep` samples along it (each holding its
    // value there) and at its last, isLast true on a change's final call. The
    // calls are in time order within a change, not across changes: a host sorts
    // what it collects. A superseded change is skipped.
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

            // A ramp that starts past the block holds its start value in it.
            auto at = [&change](int sample) noexcept
            { return change.valueAt(std::max(sample, change.sampleOffset)); };

            for (auto sample = first; sample < last; sample += stride)
                visit(position, sample, at(sample), false);

            visit(position, last, at(last), true);
        }
    }

    // Consecutive sub-blocks covering [0, numSamples): visit(start, length),
    // a new one at each change's offset and, while a ramp runs, at most
    // `rampStep` samples long. Within one, a plugin that reads
    // valueAt(index, start, current) once is never more than `rampStep`
    // samples behind a ramp and never misses a step.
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
