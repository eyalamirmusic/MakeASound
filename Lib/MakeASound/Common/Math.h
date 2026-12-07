#pragma once

#include <concepts>
#include <numbers>

namespace MakeASound::Math
{

template <std::floating_point T>
inline constexpr auto twoPi = T(2) * std::numbers::pi_v<T>;

// A NaN passes through, so the caller's own finiteness check still sees it.
float clampUnit(float value) noexcept;
double clampUnit(double value) noexcept;

float finiteOr(float value, float fallback) noexcept;
double finiteOr(double value, double fallback) noexcept;

float decibelsToGain(float decibels) noexcept;
double decibelsToGain(double decibels) noexcept;

// A magnitude in dB, never below floorDb; a NaN passes through.
float gainToDecibels(float gain, float floorDb) noexcept;
double gainToDecibels(double gain, double floorDb) noexcept;

} // namespace MakeASound::Math
