#pragma once

#include <utility>

namespace MakeASound
{

template <class Fn>
void ignoreExceptions(Fn&& fn) noexcept
{
    try
    {
        std::forward<Fn>(fn)();
    }
    catch (...)
    {
    }
}

// Returns fn's result, or fallback if fn throws.
template <class T, class Fn>
T tryOr(T fallback, Fn&& fn) noexcept
{
    try
    {
        return std::forward<Fn>(fn)();
    }
    catch (...)
    {
        return fallback;
    }
}

} // namespace MakeASound
