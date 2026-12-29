#include "Math.h"

#include <algorithm>
#include <cmath>

namespace MakeASound::Math
{

namespace
{
template <typename T>
T clampUnitOf(T value) noexcept
{
    return std::clamp(value, T(0), T(1));
}

template <typename T>
T finiteOrOf(T value, T fallback) noexcept
{
    return std::isfinite(value) ? value : fallback;
}

template <typename T>
T decibelsToGainOf(T decibels) noexcept
{
    return std::pow(T(10), decibels / T(20));
}

template <typename T>
T gainToDecibelsOf(T gain, T floorDb) noexcept
{
    auto decibels = T(20) * std::log10(gain);
    return decibels < floorDb ? floorDb : decibels;
}
} // namespace

float clampUnit(float value) noexcept
{
    return clampUnitOf(value);
}

double clampUnit(double value) noexcept
{
    return clampUnitOf(value);
}

float finiteOr(float value, float fallback) noexcept
{
    return finiteOrOf(value, fallback);
}

double finiteOr(double value, double fallback) noexcept
{
    return finiteOrOf(value, fallback);
}

float decibelsToGain(float decibels) noexcept
{
    return decibelsToGainOf(decibels);
}

double decibelsToGain(double decibels) noexcept
{
    return decibelsToGainOf(decibels);
}

float gainToDecibels(float gain, float floorDb) noexcept
{
    return gainToDecibelsOf(gain, floorDb);
}

double gainToDecibels(double gain, double floorDb) noexcept
{
    return gainToDecibelsOf(gain, floorDb);
}

} // namespace MakeASound::Math
