#pragma once

#include "FFTKernel/FFTKernel.h"
#include "Spectrum.h"

namespace MakeASound::DSP::Detail
{

// In natural order. Pairs hold each value's real part next to its imaginary one.
class ComplexFFT
{
public:
    ComplexFFT() noexcept = default;

    // Allocates. The size must be a power of two.
    explicit ComplexFFT(int sizeToUse);

    // Allocation-free. Unscaled.
    void forward(ConstChannel pairs, Channel real, Channel imaginary) noexcept;

    // Allocation-free. Unscaled. Overwrites real and imaginary.
    void inverse(Channel real, Channel imaginary, Channel pairs) noexcept;

private:
    int getSize() const noexcept { return scratch.getNumBins(); }
    bool usesKernel() const noexcept { return !kernelTable.isEmpty(); }

    void runPlainPasses(Channel real, Channel imaginary) noexcept;

    ComplexFFTKernel kernel;
    Buffer kernelTable;
    Spectrum plainTwiddles;
    Spectrum scratch;
};

// Bin k holds exp(-2 * pi * i * k / period).
Spectrum makeTwiddles(int numTwiddles, int period);

} // namespace MakeASound::DSP::Detail
