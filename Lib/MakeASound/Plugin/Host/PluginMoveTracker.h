#pragma once

#include "PluginWrapper.h"

#include <atomic>
#include <memory>

namespace MakeASound
{

// The normalized value each parameter the host knows held when the host last
// heard of it, so an adapter can tell the host of the moves the plugin made
// itself: a preset it loaded, a randomize, a MIDI learn. Allocation-free after
// construction.
class PluginMoveTracker
{
public:
    // Tracks, in declaration order, every index for which `isTracked(index)`.
    template <typename IsTracked>
    PluginMoveTracker(const PluginWrapper& wrapperToUse, IsTracked&& isTracked)
        : wrapper(wrapperToUse)
    {
        auto size = wrapper.plugin().parameters().size();
        baselines = std::make_unique<std::atomic<float>[]>(
            static_cast<size_t>(std::max(0, size)));

        for (auto index = 0; index < size; ++index)
            if (isTracked(index))
                tracked.add(index);

        takeAllAsBaseline();
    }

    const Vector<int>& indices() const noexcept { return tracked; }

    // The host already has the value: no move is reported for it.
    void takeAsBaseline(int index, float normalized) noexcept
    {
        baselines[static_cast<size_t>(index)].store(normalized,
                                                    std::memory_order_relaxed);
    }

    void takeAsBaseline(int index) noexcept
    {
        takeAsBaseline(index, wrapper.getNormalizedParameter(index));
    }

    void takeAllAsBaseline() noexcept
    {
        for (auto index: tracked)
            takeAsBaseline(index);
    }

    // What the wrapper's last applyParameterChanges() set: host automation.
    void takeAppliedAsBaseline() noexcept
    {
        for (auto index: wrapper.appliedParameters())
            takeAsBaseline(index);
    }

    // emit(index, normalized) for each parameter that moved since its baseline,
    // which then becomes the baseline. A held parameter is the editor's gesture,
    // which the host hears of on its own, and one that reports no plugin moves
    // is left for the host to read when told: neither is emitted.
    template <typename Emit>
    void emitMoves(Emit&& emit) noexcept
    {
        const auto& list = wrapper.plugin().parameters();

        for (auto index: tracked)
        {
            auto value = wrapper.getNormalizedParameter(index);
            auto& baseline = baselines[static_cast<size_t>(index)];

            if (value == baseline.load(std::memory_order_relaxed))
                continue;

            baseline.store(value, std::memory_order_relaxed);

            if (!wrapper.isParameterHeld(index)
                && list.entry(index).reportsPluginMoves)
                emit(index, value);
        }
    }

private:
    const PluginWrapper& wrapper;
    Vector<int> tracked;
    std::unique_ptr<std::atomic<float>[]> baselines;
};

} // namespace MakeASound
