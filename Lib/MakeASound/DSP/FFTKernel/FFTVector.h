#pragma once

// See "The FFT's vector kernel" in Docs/Invariants.md.

#include <ESIMD/Vector.h>

namespace MakeASound::DSP::Detail
{
namespace
{
using FFTLanes = esimd::F32;

constexpr auto fftLanes = FFTLanes::lanes;

struct FFTPointers
{
    FFTPointers operator+(int offset) const noexcept
    {
        return {real + offset, imaginary + offset};
    }

    float* real = nullptr;
    float* imaginary = nullptr;
};

struct FFTRealImaginaryPairs
{
    FFTRealImaginaryPairs operator+(int offset) const noexcept
    {
        return {values + 2 * offset};
    }

    const float* values = nullptr;
};

struct FFTImaginaryRealPairs
{
    FFTImaginaryRealPairs operator+(int offset) const noexcept
    {
        return {values + 2 * offset};
    }

    float* values = nullptr;
};

struct FFTVector
{
    static FFTVector load(const float* real, const float* imaginary) noexcept
    {
        return {FFTLanes::load(real), FFTLanes::load(imaginary)};
    }

    static FFTVector load(const FFTPointers& source) noexcept
    {
        return load(source.real, source.imaginary);
    }

    static FFTVector load(const FFTRealImaginaryPairs& source) noexcept
    {
        auto low = FFTLanes::load(source.values);
        auto high = FFTLanes::load(source.values + fftLanes);

        return {FFTLanes::deinterleaveEven(low, high),
                FFTLanes::deinterleaveOdd(low, high)};
    }

    static FFTVector load(const float* values) noexcept
    {
        return load(values, values + fftLanes);
    }

    static FFTVector loadBroadcast(const float* values) noexcept
    {
        return {FFTLanes::loadBroadcast(values),
                FFTLanes::loadBroadcast(values + 1)};
    }

    void store(const FFTPointers& target) const noexcept
    {
        FFTLanes::store(target.real, real);
        FFTLanes::store(target.imaginary, imaginary);
    }

    void store(const FFTImaginaryRealPairs& target) const noexcept
    {
        FFTLanes::store(target.values, FFTLanes::interleaveLow(imaginary, real));
        FFTLanes::store(target.values + fftLanes,
                        FFTLanes::interleaveHigh(imaginary, real));
    }

    FFTVector operator+(const FFTVector& other) const noexcept
    {
        return {real + other.real, imaginary + other.imaginary};
    }

    FFTVector operator-(const FFTVector& other) const noexcept
    {
        return {real - other.real, imaginary - other.imaginary};
    }

    FFTVector operator*(const FFTVector& other) const noexcept
    {
        return {(real * other.real).fnma(imaginary, other.imaginary),
                (real * other.imaginary).fma(imaginary, other.real)};
    }

    FFTVector plusQuarterTurnOf(const FFTVector& other) const noexcept
    {
        return {real - other.imaginary, imaginary + other.real};
    }

    FFTVector minusQuarterTurnOf(const FFTVector& other) const noexcept
    {
        return {real + other.imaginary, imaginary - other.real};
    }

    FFTVector plusConjugateOf(const FFTVector& other) const noexcept
    {
        return {real + other.real, imaginary - other.imaginary};
    }

    FFTVector minusConjugateOf(const FFTVector& other) const noexcept
    {
        return {real - other.real, imaginary + other.imaginary};
    }

    static FFTVector conjugateOfDifference(const FFTVector& a,
                                           const FFTVector& b) noexcept
    {
        return {a.real - b.real, b.imaginary - a.imaginary};
    }

    FFTVector plusProduct(const FFTVector& a, const FFTVector& b) const noexcept
    {
        return {real.fma(a.real, b.real).fnma(a.imaginary, b.imaginary),
                imaginary.fma(a.real, b.imaginary).fma(a.imaginary, b.real)};
    }

    FFTVector scaledBy(const FFTLanes& scale) const noexcept
    {
        return {real * scale, imaginary * scale};
    }

    FFTVector plusScaled(const FFTVector& other,
                         const FFTLanes& scale) const noexcept
    {
        return {real.fma(other.real, scale), imaginary.fma(other.imaginary, scale)};
    }

    FFTVector minusScaled(const FFTVector& other,
                          const FFTLanes& scale) const noexcept
    {
        return {real.fnma(other.real, scale),
                imaginary.fnma(other.imaginary, scale)};
    }

    FFTVector reversed() const noexcept
    {
        return {real.reverse(), imaginary.reverse()};
    }

    FFTLanes real;
    FFTLanes imaginary;
};
} // namespace

} // namespace MakeASound::DSP::Detail
