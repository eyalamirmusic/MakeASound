#pragma once

// Internal to the hosted formats.

#include "../Audio/BusLayout.h"

namespace MakeASound::Hosting
{

inline bool sameChannelCounts(const Vector<Bus>& a,
                              const Vector<Bus>& b,
                              int firstBus = 0) noexcept
{
    if (a.size() != b.size())
        return false;

    for (auto i = firstBus; i < a.size(); ++i)
        if (a[i].numChannels != b[i].numChannels)
            return false;

    return true;
}

inline bool sameChannelCounts(const BusLayout& a, const BusLayout& b) noexcept
{
    return sameChannelCounts(a.inputs, b.inputs)
           && sameChannelCounts(a.outputs, b.outputs);
}

// The first bus's channel count, or 0 with no buses.
inline int mainChannels(const Vector<Bus>& buses) noexcept
{
    return buses.empty() ? 0 : buses[0].numChannels;
}

} // namespace MakeASound::Hosting
