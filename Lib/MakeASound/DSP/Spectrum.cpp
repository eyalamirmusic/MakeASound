#include "Spectrum.h"

#include "FFTKernel/FFTKernel.h"

namespace MakeASound::DSP
{
namespace
{
constexpr auto realChannel = 0;
constexpr auto imaginaryChannel = 1;
constexpr auto numParts = 2;
} // namespace

Spectrum::Spectrum(int numBinsToUse)
    : bins(numParts, numBinsToUse)
{
}

Channel Spectrum::getReal() noexcept
{
    return bins.isEmpty() ? Channel {} : bins[realChannel];
}

ConstChannel Spectrum::getReal() const noexcept
{
    return bins.isEmpty() ? ConstChannel {} : bins[realChannel];
}

Channel Spectrum::getImaginary() noexcept
{
    return bins.isEmpty() ? Channel {} : bins[imaginaryChannel];
}

ConstChannel Spectrum::getImaginary() const noexcept
{
    return bins.isEmpty() ? ConstChannel {} : bins[imaginaryChannel];
}

void multiplyAdd(const ConstSpectrumView& a,
                 const ConstSpectrumView& b,
                 const SpectrumView& sum) noexcept
{
    auto numBins = sum.getNumBins();

    if (a.getNumBins() != numBins || b.getNumBins() != numBins)
        return;

    Detail::chooseSpectrumKernel(numBins).multiplyAdd(numBins,
                                                      a.getReal().data(),
                                                      a.getImaginary().data(),
                                                      b.getReal().data(),
                                                      b.getImaginary().data(),
                                                      sum.getReal().data(),
                                                      sum.getImaginary().data());
}

void getMagnitudes(const Spectrum& spectrum, Channel magnitudes) noexcept
{
    auto numBins = spectrum.getNumBins();

    if (magnitudes.size() != numBins)
    {
        magnitudes.fill(0.f);
        return;
    }

    Detail::chooseSpectrumKernel(numBins).getMagnitudes(
        numBins,
        spectrum.getReal().data(),
        spectrum.getImaginary().data(),
        magnitudes.data());
}

} // namespace MakeASound::DSP
