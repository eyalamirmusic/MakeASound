#pragma once

#include "ComplexFFT.h"

namespace MakeASound::DSP
{

// One instance serves one thread at a time.
class FFT
{
public:
    // Powers of two from 2 to 2^30.
    static bool isSupportedSize(int size) noexcept;

    // 0 above the largest supported size.
    static int getNextSupportedSize(int minimumSize) noexcept;

    // Allocates. With an unsupported size, getSize() is 0 and every result is silent.
    explicit FFT(int sizeToUse);

    int getSize() const noexcept;
    int getNumBins() const noexcept { return packed.getNumBins(); }

    // Allocates.
    Spectrum makeSpectrum() const;

    // Allocation-free, unscaled. Silent on a size mismatch. No overlap allowed.
    void forward(ConstChannel signal, const SpectrumView& spectrum) noexcept;

    // Allocation-free. Undoes forward(), scaling included, under the same conditions.
    void inverse(const ConstSpectrumView& spectrum, Channel signal) noexcept;

private:
    bool accepts(ConstChannel signal, int numBins) const noexcept;

    Detail::ComplexFFT halfSizeTransform;
    Detail::RealFFTKernel passes;
    Spectrum forwardTwiddles;
    Spectrum inverseTwiddles;
    Spectrum packed;
};

} // namespace MakeASound::DSP
