#include "ComplexFFT.h"

#include "../Common/Math.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace MakeASound::DSP::Detail
{
namespace
{
struct SplitPointers
{
    float* real = nullptr;
    float* imaginary = nullptr;
};

void splitIntoHalves(const SplitPointers& source,
                     const SplitPointers& target,
                     ConstChannel twiddleReal,
                     ConstChannel twiddleImaginary,
                     int transformLength,
                     int numInterleavedTransforms) noexcept
{
    auto halfLength = transformLength / 2;
    auto halfSize = halfLength * numInterleavedTransforms;

    for (auto row = 0; row < halfLength; ++row)
    {
        auto cosine = twiddleReal[row * numInterleavedTransforms];
        auto sine = twiddleImaginary[row * numInterleavedTransforms];

        for (auto column = 0; column < numInterleavedTransforms; ++column)
        {
            auto first = row * numInterleavedTransforms + column;
            auto second = first + halfSize;
            auto even = first + row * numInterleavedTransforms;
            auto odd = even + numInterleavedTransforms;

            auto differenceReal = source.real[first] - source.real[second];
            auto differenceImaginary =
                source.imaginary[first] - source.imaginary[second];

            target.real[even] = source.real[first] + source.real[second];
            target.imaginary[even] =
                source.imaginary[first] + source.imaginary[second];

            target.real[odd] = differenceReal * cosine - differenceImaginary * sine;
            target.imaginary[odd] =
                differenceReal * sine + differenceImaginary * cosine;
        }
    }
}
} // namespace

ComplexFFT::ComplexFFT(int sizeToUse)
    : kernel(chooseComplexFFTKernel(sizeToUse))
    , scratch(sizeToUse)
{
    if (sizeToUse < kernel.minSize)
    {
        plainTwiddles = makeTwiddles(sizeToUse / 2, sizeToUse);
        return;
    }

    kernelTable = Buffer {1, kernel.getTableSize(sizeToUse)};
    kernel.fillTable(sizeToUse, kernelTable.getChannelPointer(0));
}

void ComplexFFT::forward(ConstChannel pairs,
                         Channel real,
                         Channel imaginary) noexcept
{
    if (!usesKernel())
    {
        for (auto index = 0; index < getSize(); ++index)
        {
            real[index] = pairs[2 * index];
            imaginary[index] = pairs[2 * index + 1];
        }

        runPlainPasses(real, imaginary);
        return;
    }

    kernel.forward(getSize(),
                   kernelTable.getChannelPointer(0),
                   pairs.data(),
                   real.data(),
                   imaginary.data(),
                   scratch.getReal().data(),
                   scratch.getImaginary().data());
}

void ComplexFFT::inverse(Channel real, Channel imaginary, Channel pairs) noexcept
{
    if (!usesKernel())
    {
        runPlainPasses(imaginary, real);

        for (auto index = 0; index < getSize(); ++index)
        {
            pairs[2 * index] = real[index];
            pairs[2 * index + 1] = imaginary[index];
        }

        return;
    }

    kernel.inverse(getSize(),
                   kernelTable.getChannelPointer(0),
                   real.data(),
                   imaginary.data(),
                   pairs.data(),
                   scratch.getReal().data(),
                   scratch.getImaginary().data());
}

void ComplexFFT::runPlainPasses(Channel real, Channel imaginary) noexcept
{
    const auto output = SplitPointers {real.data(), imaginary.data()};

    auto source = output;
    auto target =
        SplitPointers {scratch.getReal().data(), scratch.getImaginary().data()};

    auto twiddleReal = std::as_const(plainTwiddles).getReal();
    auto twiddleImaginary = std::as_const(plainTwiddles).getImaginary();
    auto numInterleavedTransforms = 1;

    for (auto length = getSize(); length > 1; length /= 2)
    {
        splitIntoHalves(source,
                        target,
                        twiddleReal,
                        twiddleImaginary,
                        length,
                        numInterleavedTransforms);

        std::swap(source, target);
        numInterleavedTransforms *= 2;
    }

    if (source.real != output.real)
    {
        std::copy_n(source.real, getSize(), output.real);
        std::copy_n(source.imaginary, getSize(), output.imaginary);
    }
}

Spectrum makeTwiddles(int numTwiddles, int period)
{
    auto twiddles = Spectrum {numTwiddles};
    auto real = twiddles.getReal();
    auto imaginary = twiddles.getImaginary();

    for (auto index = 0; index < numTwiddles; ++index)
    {
        auto angle = -Math::twoPi<double> * index / period;
        real[index] = static_cast<float>(std::cos(angle));
        imaginary[index] = static_cast<float>(std::sin(angle));
    }

    return twiddles;
}

} // namespace MakeASound::DSP::Detail
