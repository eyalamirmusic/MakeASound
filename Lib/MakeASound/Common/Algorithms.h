#pragma once

#include <algorithm>
#include <iterator>
#include <utility>

namespace MakeASound::Algorithms
{

// Audio-thread safe. The element copy and the comparator must not throw.
template <class Container, class Compare>
void stableInsertionSort(Container& c, Compare less) noexcept
{
    auto first = c.begin();
    auto last = c.end();

    if (first == last)
        return;

    for (auto it = std::next(first); it != last; ++it)
    {
        auto key = *it;
        auto slot = it;
        while (slot > first && less(key, *(slot - 1)))
        {
            *slot = *(slot - 1);
            --slot;
        }
        *slot = key;
    }
}

// Allocation-free once `scratch` has c's capacity. Elements must be cheap to copy.
template <class Container, class Compare>
void stableMergeSort(Container& c, Container& scratch, Compare less) noexcept
{
    auto size = c.size();

    if (size < 2)
        return;

    if (scratch.capacity() < size)
    {
        stableInsertionSort(c, less);
        return;
    }

    scratch.resize(size);
    auto* from = c.data();
    auto* to = scratch.data();

    for (auto width = 1; width < size; width *= 2)
    {
        for (auto start = 0; start < size; start += 2 * width)
        {
            auto mid = std::min(start + width, size);
            auto end = std::min(start + 2 * width, size);
            auto left = start;
            auto right = mid;
            auto out = start;

            while (left < mid && right < end)
                to[out++] =
                    less(from[right], from[left]) ? from[right++] : from[left++];

            while (left < mid)
                to[out++] = from[left++];

            while (right < end)
                to[out++] = from[right++];
        }

        std::swap(from, to);
    }

    if (from != c.data())
        std::copy_n(from, size, c.data());
}

template <class Container>
void stableInsertionSort(Container& c) noexcept
{
    stableInsertionSort(c,
                        [](const auto& a, const auto& b) noexcept { return a < b; });
}

} // namespace MakeASound::Algorithms
