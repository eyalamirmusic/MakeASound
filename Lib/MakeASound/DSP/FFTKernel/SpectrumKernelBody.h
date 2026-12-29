#pragma once

// See "The FFT's vector kernel" in Docs/Invariants.md.

#include "FFTVector.h"

namespace MakeASound::DSP::Detail
{
namespace
{
void multiplyAddFFTBins(int numBins,
                        const float* aReal,
                        const float* aImaginary,
                        const float* bReal,
                        const float* bImaginary,
                        float* sumReal,
                        float* sumImaginary) noexcept
{
    const auto sums = FFTPointers {sumReal, sumImaginary};
    auto bin = 0;

    for (; bin <= numBins - fftLanes; bin += fftLanes)
    {
        auto a = FFTVector::load(aReal + bin, aImaginary + bin);
        auto b = FFTVector::load(bReal + bin, bImaginary + bin);

        FFTVector::load(sums + bin).plusProduct(a, b).store(sums + bin);
    }

    for (; bin < numBins; ++bin)
    {
        auto real = aReal[bin] * bReal[bin] - aImaginary[bin] * bImaginary[bin];
        auto imaginary = aReal[bin] * bImaginary[bin] + aImaginary[bin] * bReal[bin];

        sumReal[bin] += real;
        sumImaginary[bin] += imaginary;
    }
}

float getFFTBinMagnitude(float real, float imaginary) noexcept
{
    float lanes[fftLanes];
    auto power = FFTLanes::broadcast(real * real + imaginary * imaginary);
    FFTLanes::store(lanes, FFTLanes::sqrt(power));
    return lanes[0];
}

void getFFTBinMagnitudes(int numBins,
                         const float* real,
                         const float* imaginary,
                         float* magnitudes) noexcept
{
    auto bin = 0;

    for (; bin <= numBins - fftLanes; bin += fftLanes)
    {
        auto bins = FFTVector::load(real + bin, imaginary + bin);
        auto power = (bins.real * bins.real).fma(bins.imaginary, bins.imaginary);

        FFTLanes::store(magnitudes + bin, FFTLanes::sqrt(power));
    }

    for (; bin < numBins; ++bin)
        magnitudes[bin] = getFFTBinMagnitude(real[bin], imaginary[bin]);
}
} // namespace

} // namespace MakeASound::DSP::Detail
