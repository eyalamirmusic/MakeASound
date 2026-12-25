#pragma once

// See "The FFT's vector kernel" in Docs/Invariants.md.

#include "FFTVector.h"

namespace MakeASound::DSP::Detail
{
namespace
{
void combineMirroredFFTBins(int lastBin,
                            float scale,
                            const float* twiddleReal,
                            const float* twiddleImaginary,
                            const float* real,
                            const float* imaginary,
                            float* targetReal,
                            float* targetImaginary) noexcept
{
    const auto target = FFTPointers {targetReal, targetImaginary};
    const auto scales = FFTLanes::broadcast(scale);
    auto bin = 0;

    for (; bin <= lastBin / 2 - fftLanes; bin += fftLanes)
    {
        auto firstMirror = lastBin - bin - fftLanes + 1;

        auto bins = FFTVector::load(real + bin, imaginary + bin);
        auto mirrors =
            FFTVector::load(real + firstMirror, imaginary + firstMirror).reversed();
        auto twiddles = FFTVector::load(twiddleReal + bin, twiddleImaginary + bin);

        auto sum = bins.plusConjugateOf(mirrors).scaledBy(scales);
        auto turned = bins.minusConjugateOf(mirrors) * twiddles;

        (sum + turned).store(target + bin);
        FFTVector::conjugateOfDifference(sum, turned)
            .reversed()
            .store(target + firstMirror);
    }

    for (; bin <= lastBin / 2; ++bin)
    {
        auto mirror = lastBin - bin;

        auto sumReal = (real[bin] + real[mirror]) * scale;
        auto sumImaginary = (imaginary[bin] - imaginary[mirror]) * scale;
        auto differenceReal = real[bin] - real[mirror];
        auto differenceImaginary = imaginary[bin] + imaginary[mirror];

        auto cosine = twiddleReal[bin];
        auto sine = twiddleImaginary[bin];
        auto turnedReal = differenceReal * cosine - differenceImaginary * sine;
        auto turnedImaginary = differenceReal * sine + differenceImaginary * cosine;

        targetReal[bin] = sumReal + turnedReal;
        targetImaginary[bin] = sumImaginary + turnedImaginary;
        targetReal[mirror] = sumReal - turnedReal;
        targetImaginary[mirror] = turnedImaginary - sumImaginary;
    }
}
} // namespace

} // namespace MakeASound::DSP::Detail
