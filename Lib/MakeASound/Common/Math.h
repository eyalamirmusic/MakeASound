#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <numbers>

namespace MakeASound::Math
{

template <std::floating_point T>
inline constexpr auto twoPi = T(2) * std::numbers::pi_v<T>;

// A NaN passes through, so the caller's own finiteness check still sees it.
template <std::floating_point T>
constexpr T clampUnit(T value) noexcept
{
    return std::clamp(value, T(0), T(1));
}

template <std::floating_point T>
T finiteOr(T value, T fallback) noexcept
{
    return std::isfinite(value) ? value : fallback;
}

template <std::floating_point T>
T decibelsToGain(T decibels) noexcept
{
    return std::pow(T(10), decibels / T(20));
}

// A magnitude in dB, never below floorDb; a NaN passes through.
template <std::floating_point T>
T gainToDecibels(T gain, T floorDb) noexcept
{
    auto decibels = T(20) * std::log10(gain);
    return decibels < floorDb ? floorDb : decibels;
}

} // namespace MakeASound::Math
