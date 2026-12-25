#include "FFT.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace MakeASound::DSP
{
namespace
{
constexpr auto minSize = 2;
constexpr auto maxSize = 1 << 30;
constexpr auto forwardScale = 0.5f;

float getInverseScale(int size) noexcept
{
    return 1.f / static_cast<float>(size);
}

Spectrum makeForwardTwiddles(int size)
{
    auto twiddles = Detail::makeTwiddles(size / 4 + 1, size);
    auto real = twiddles.getReal();
    auto imaginary = twiddles.getImaginary();

    for (auto bin = 0; bin < twiddles.getNumBins(); ++bin)
    {
        auto cosine = real[bin];
        real[bin] = imaginary[bin] * forwardScale;
        imaginary[bin] = -cosine * forwardScale;
    }

    return twiddles;
}

Spectrum makeInverseTwiddles(int size)
{
    auto twiddles = Detail::makeTwiddles(size / 4 + 1, size);
    auto real = twiddles.getReal();
    auto imaginary = twiddles.getImaginary();
    auto scale = getInverseScale(size);

    for (auto bin = 0; bin < twiddles.getNumBins(); ++bin)
    {
        auto cosine = real[bin];
        real[bin] = imaginary[bin] * scale;
        imaginary[bin] = cosine * scale;
    }

    return twiddles;
}
} // namespace

bool FFT::isSupportedSize(int size) noexcept
{
    return size >= minSize && std::has_single_bit(static_cast<unsigned>(size));
}

int FFT::getNextSupportedSize(int minimumSize) noexcept
{
    if (minimumSize > maxSize)
        return 0;

    auto size = static_cast<unsigned>(std::max(minSize, minimumSize));
    return static_cast<int>(std::bit_ceil(size));
}

FFT::FFT(int sizeToUse)
{
    if (!isSupportedSize(sizeToUse))
        return;

    halfSizeTransform = Detail::ComplexFFT {sizeToUse / 2};
    passes = Detail::chooseRealFFTKernel(sizeToUse / 2);
    forwardTwiddles = makeForwardTwiddles(sizeToUse);
    inverseTwiddles = makeInverseTwiddles(sizeToUse);
    packed = Spectrum {sizeToUse / 2 + 1};
}

int FFT::getSize() const noexcept
{
    return getNumBins() > 0 ? 2 * (getNumBins() - 1) : 0;
}

Spectrum FFT::makeSpectrum() const
{
    return Spectrum {getNumBins()};
}

bool FFT::accepts(ConstChannel signal, int numBins) const noexcept
{
    return getSize() > 0 && signal.size() == getSize() && numBins == getNumBins();
}

void FFT::forward(ConstChannel signal, const SpectrumView& spectrum) noexcept
{
    if (!accepts(signal, spectrum.getNumBins()))
    {
        spectrum.clear();
        return;
    }

    auto real = spectrum.getReal();
    auto imaginary = spectrum.getImaginary();
    auto nyquist = getNumBins() - 1;

    halfSizeTransform.forward(signal, real, imaginary);

    real[nyquist] = real[0];
    imaginary[nyquist] = imaginary[0];

    passes.combineMirroredBins(nyquist,
                               forwardScale,
                               forwardTwiddles.getReal().data(),
                               forwardTwiddles.getImaginary().data(),
                               real.data(),
                               imaginary.data(),
                               real.data(),
                               imaginary.data());

    imaginary[0] = 0.f;
    imaginary[nyquist] = 0.f;
}

void FFT::inverse(const ConstSpectrumView& spectrum, Channel signal) noexcept
{
    if (!accepts(signal, spectrum.getNumBins()))
    {
        signal.fill(0.f);
        return;
    }

    auto real = spectrum.getReal();
    auto imaginary = spectrum.getImaginary();
    auto packedReal = packed.getReal();
    auto packedImaginary = packed.getImaginary();
    auto nyquist = getNumBins() - 1;
    auto scale = getInverseScale(getSize());

    passes.combineMirroredBins(nyquist,
                               scale,
                               inverseTwiddles.getReal().data(),
                               inverseTwiddles.getImaginary().data(),
                               real.data(),
                               imaginary.data(),
                               packedReal.data(),
                               packedImaginary.data());

    packedReal[0] = (real[0] + real[nyquist]) * scale;
    packedImaginary[0] = (real[0] - real[nyquist]) * scale;

    halfSizeTransform.inverse(packedReal, packedImaginary, signal);
}

} // namespace MakeASound::DSP
