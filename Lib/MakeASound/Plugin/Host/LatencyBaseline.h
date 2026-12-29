#pragma once

#include "../Core/Plugin.h"

#include <algorithm>
#include <atomic>
#include <optional>

namespace MakeASound
{

// The latency the host last read, against which an adapter decides whether to
// tell it the plugin's latency moved. Any thread.
class LatencyBaseline
{
public:
    static int latencyOf(const Plugin& plugin) noexcept
    {
        return std::max(0, plugin.latencySamples());
    }

    // The host reads the latency: it becomes the baseline.
    int read(const Plugin& plugin) noexcept
    {
        auto latency = latencyOf(plugin);
        baseline = latency;
        return latency;
    }

    // As read(); true when the host had read a different latency before.
    bool rebase(const Plugin& plugin) noexcept
    {
        auto latency = latencyOf(plugin);
        auto previous = baseline.exchange(latency);
        return previous != unread && previous != latency;
    }

    // The baseline is the plugin's latency, which it is not before any read.
    bool isCurrent(const Plugin& plugin) const noexcept
    {
        return baseline.load() == latencyOf(plugin);
    }

    // The host read a latency, and the plugin's is no longer it.
    bool hasMoved(const Plugin& plugin) const noexcept
    {
        auto known = baseline.load();
        return known != unread && known != latencyOf(plugin);
    }

    // The plugin's changed latency, for the one caller that moves the baseline
    // to it, so a read racing in between is never told a stale figure. Before
    // any read there is nothing to tell, unless `evenUnread`.
    std::optional<int> takeChange(const Plugin& plugin,
                                  bool evenUnread = false) noexcept
    {
        auto latency = latencyOf(plugin);
        auto previous = baseline.load();

        do
        {
            if ((previous == unread && !evenUnread) || previous == latency)
                return std::nullopt;
        } while (!baseline.compare_exchange_weak(previous, latency));

        return latency;
    }

private:
    static constexpr int unread = -1;

    std::atomic<int> baseline {unread};
};

// The plugin's tail in samples as a host's type, `infinite` for infiniteTail.
template <typename T>
T tailAs(const Plugin& plugin, T infinite) noexcept
{
    auto tail = plugin.tailSamples();

    if (tail == Plugin::infiniteTail)
        return infinite;

    return static_cast<T>(std::max(0, tail));
}

} // namespace MakeASound
