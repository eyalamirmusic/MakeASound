#include "FFTKernel.h"

#include <ESIMD/KernelTiers.h>

namespace MakeASound::DSP::Detail
{
namespace
{
const auto& getRunnableFFTKernels() noexcept
{
    static const auto kernels = esimd::runnableKernels<FFTKernel>();
    return kernels;
}

template <typename Operations>
const Operations& chooseWidestFFTKernel(Operations FFTKernel::* operations,
                                        int size) noexcept
{
    const auto& kernels = getRunnableFFTKernels();
    const auto* chosen = kernels.begin();
    auto widestMinSize = 0;

    for (const auto& kernel: kernels)
    {
        auto minSize = (kernel.*operations).minSize;

        if (minSize <= size && minSize >= widestMinSize)
        {
            chosen = &kernel;
            widestMinSize = minSize;
        }
    }

    return chosen->*operations;
}
} // namespace

const ComplexFFTKernel& chooseComplexFFTKernel(int size) noexcept
{
    return chooseWidestFFTKernel(&FFTKernel::complexTransform, size);
}

const RealFFTKernel& chooseRealFFTKernel(int lastBin) noexcept
{
    return chooseWidestFFTKernel(&FFTKernel::realPasses, lastBin);
}

const SpectrumKernel& chooseSpectrumKernel(int numBins) noexcept
{
    return chooseWidestFFTKernel(&FFTKernel::spectrum, numBins);
}

} // namespace MakeASound::DSP::Detail
