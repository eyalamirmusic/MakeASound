// See "The FFT's vector kernel" in Docs/Invariants.md.

#include "FFTKernel.h"

#include "ComplexFFTKernelBody.h"
#include "RealFFTKernelBody.h"
#include "SpectrumKernelBody.h"

#include <ESIMD/KernelTiers.h>

namespace MakeASound::DSP::Detail
{
namespace
{
constexpr auto compiledFFTKernel =
    FFTKernel {.complexTransform = {.minSize = fftLanes * fftLanes,
                                    .getTableSize = getComplexFFTTableSize,
                                    .fillTable = fillComplexFFTTable,
                                    .forward = runForwardComplexFFT,
                                    .inverse = runInverseComplexFFT},
               .realPasses = {.minSize = 2 * fftLanes,
                              .combineMirroredBins = combineMirroredFFTBins},
               .spectrum = {.minSize = fftLanes,
                            .multiplyAdd = multiplyAddFFTBins,
                            .getMagnitudes = getFFTBinMagnitudes}};
} // namespace

} // namespace MakeASound::DSP::Detail

namespace esimd
{

MakeASound::DSP::Detail::FFTKernel
    exportKernel(KernelFor<MakeASound::DSP::Detail::FFTKernel, ThisTier>) noexcept
{
    return MakeASound::DSP::Detail::compiledFFTKernel;
}

} // namespace esimd
