#include "GPUFFT.h"

#include "GPUBuffers.h"
#include "GPUFFTKernels.h"

#include "../DSP/FFT.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace MakeASound
{
namespace
{
constexpr auto minGPUFFTSize = 1 << 5;
constexpr auto maxGPUFFTSize = 1 << 20;

struct GPUFFTTable
{
    explicit GPUFFTTable(int size)
        : real(static_cast<std::size_t>(size))
        , imaginary(static_cast<std::size_t>(size))
    {
    }

    void set(int index, double realValue, double imaginaryValue) noexcept
    {
        real[static_cast<std::size_t>(index)] = static_cast<float>(realValue);
        imaginary[static_cast<std::size_t>(index)] =
            static_cast<float>(imaginaryValue);
    }

    std::vector<float> real;
    std::vector<float> imaginary;
};

struct GPUFFTBins
{
    GPUFFTBins(eacp::GPU::Device& device, int size)
        : real(device.makeBuffer(Detail::getFloatBytes(size)))
        , imaginary(device.makeBuffer(Detail::getFloatBytes(size)))
    {
    }

    GPUFFTBins(eacp::GPU::Device& device, const GPUFFTTable& table)
        : real(Detail::makeFloatBuffer(device, table.real))
        , imaginary(Detail::makeFloatBuffer(device, table.imaginary))
    {
    }

    bool isValid() const { return real.isValid() && imaginary.isValid(); }

    eacp::GPU::Buffer real;
    eacp::GPU::Buffer imaginary;
};

int getFirstRadix(int numPoints) noexcept
{
    auto order = std::countr_zero(static_cast<unsigned>(numPoints));
    return order % 2 == 0 ? 4 : 2;
}

// exp(-2 * pi * i * leg * bin / (4 * span)) at leg * span + bin, for legs 1 to 3 of
// every radix-4 stage after the first.
GPUFFTTable makeStageTwiddles(int numPoints)
{
    auto table = GPUFFTTable {numPoints};

    for (auto span = getFirstRadix(numPoints); span < numPoints; span *= 4)
    {
        for (auto index = span; index < 4 * span; ++index)
        {
            auto leg = index / span;
            auto bin = index % span;
            auto angle = -0.5 * std::numbers::pi * leg * bin / span;
            table.set(index, std::cos(angle), std::sin(angle));
        }
    }

    return table;
}

// -i * 0.5 * exp(-pi * i * bin / numPoints), exact at both edges so that the imaginary
// parts of DC and Nyquist are zero.
GPUFFTTable makeRealBinsTwiddles(int numPoints)
{
    auto table = GPUFFTTable {numPoints > 0 ? numPoints + 1 : 0};

    for (auto bin = 1; bin < numPoints; ++bin)
    {
        auto angle = std::numbers::pi * bin / numPoints;
        table.set(bin, -0.5 * std::sin(angle), -0.5 * std::cos(angle));
    }

    if (numPoints > 0)
    {
        table.set(0, 0.0, -0.5);
        table.set(numPoints, 0.0, 0.5);
    }

    return table;
}
} // namespace

struct GPUFFT::Native
{
    Native(int sizeToUse, eacp::GPU::Device& device)
        : size(sizeToUse)
        , numPoints(size / 2)
        , numBins(size > 0 ? numPoints + 1 : 0)
        , stageTwiddles(device, makeStageTwiddles(numPoints))
        , realBinsTwiddles(device, makeRealBinsTwiddles(numPoints))
        , work {GPUFFTBins {device, numPoints}, GPUFFTBins {device, numPoints}}
        , bins(device, numBins)
        , magnitudes(device.makeBuffer(Detail::getFloatBytes(numBins)))
    {
        if (size > 0 && device.isValid())
            valid = prepare(device);
    }

    bool prepare(eacp::GPU::Device& device)
    {
        auto isFirstStageValid = getFirstRadix(numPoints) == 2
                                     ? prepareFirstStage(firstRadix2, device)
                                     : prepareFirstStage(firstRadix4, device);

        radix4.twiddlesReal = stageTwiddles.real;
        radix4.twiddlesImaginary = stageTwiddles.imaginary;
        radix4.numThreads = static_cast<unsigned>(numPoints / 4);
        radix4.prepare(device);

        realBins.twiddlesReal = realBinsTwiddles.real;
        realBins.twiddlesImaginary = realBinsTwiddles.imaginary;
        realBins.outputReal = bins.real;
        realBins.outputImaginary = bins.imaginary;
        realBins.magnitudes = magnitudes;
        realBins.numPoints = static_cast<unsigned>(numPoints);
        realBins.prepare(device);

        return isFirstStageValid && radix4.isValid() && realBins.isValid()
               && stageTwiddles.isValid() && realBinsTwiddles.isValid()
               && work[0].isValid() && work[1].isValid() && bins.isValid()
               && magnitudes.isValid();
    }

    template <typename Kernel>
    static bool prepareFirstStage(std::optional<Kernel>& kernel,
                                  eacp::GPU::Device& device)
    {
        kernel.emplace();
        kernel->prepare(device);
        return kernel->isValid();
    }

    void encode(eacp::GPU::ComputePass& pass, const eacp::GPU::Buffer& signal)
    {
        auto* source = &work[0];
        auto* destination = &work[1];
        auto firstRadix = getFirstRadix(numPoints);

        if (firstRadix == 2)
            encodeFirstStage(pass, *firstRadix2, signal, *source, numPoints / 2);
        else
            encodeFirstStage(pass, *firstRadix4, signal, *source, numPoints / 4);

        for (auto span = firstRadix; span < numPoints; span *= 4)
        {
            encodeRadix4Stage(pass, *source, *destination, span);
            std::swap(source, destination);
        }

        encodeRealBins(pass, *source);
    }

    template <typename Kernel>
    static void encodeFirstStage(eacp::GPU::ComputePass& pass,
                                 Kernel& kernel,
                                 const eacp::GPU::Buffer& signal,
                                 const GPUFFTBins& destination,
                                 int numThreads)
    {
        kernel.signal = signal;
        kernel.outputReal = destination.real;
        kernel.outputImaginary = destination.imaginary;
        kernel.numThreads = static_cast<unsigned>(numThreads);
        Detail::dispatchInOrder(pass, kernel, numThreads);
    }

    void encodeRadix4Stage(eacp::GPU::ComputePass& pass,
                           const GPUFFTBins& source,
                           const GPUFFTBins& destination,
                           int span)
    {
        radix4.inputReal = source.real;
        radix4.inputImaginary = source.imaginary;
        radix4.outputReal = destination.real;
        radix4.outputImaginary = destination.imaginary;
        radix4.span = static_cast<unsigned>(span);
        Detail::dispatchInOrder(pass, radix4, numPoints / 4);
    }

    void encodeRealBins(eacp::GPU::ComputePass& pass, const GPUFFTBins& source)
    {
        realBins.inputReal = source.real;
        realBins.inputImaginary = source.imaginary;
        Detail::dispatchInOrder(pass, realBins, numBins);
    }

    int size = 0;
    int numPoints = 0;
    int numBins = 0;
    bool valid = false;

    GPUFFTBins stageTwiddles;
    GPUFFTBins realBinsTwiddles;
    std::array<GPUFFTBins, 2> work;
    GPUFFTBins bins;
    eacp::GPU::Buffer magnitudes;

    std::optional<Detail::GPUFFTFirstRadix2Kernel> firstRadix2;
    std::optional<Detail::GPUFFTFirstRadix4Kernel> firstRadix4;
    Detail::GPUFFTRadix4Kernel radix4;
    Detail::GPUFFTRealBinsKernel realBins;
};

bool GPUFFT::isSupportedSize(int size) noexcept
{
    return size >= minGPUFFTSize && size <= maxGPUFFTSize
           && DSP::FFT::isSupportedSize(size);
}

GPUFFT::GPUFFT(int sizeToUse, eacp::GPU::Device& device)
    : native(std::make_unique<Native>(isSupportedSize(sizeToUse) ? sizeToUse : 0,
                                      device))
{
}

GPUFFT::~GPUFFT() = default;

bool GPUFFT::isValid() const noexcept
{
    return native->valid;
}

int GPUFFT::getSize() const noexcept
{
    return native->size;
}

int GPUFFT::getNumBins() const noexcept
{
    return native->numBins;
}

void GPUFFT::encode(eacp::GPU::ComputePass& pass, const eacp::GPU::Buffer& signal)
{
    if (isValid() && signal.isValid()
        && signal.size() >= Detail::getFloatBytes(getSize()))
        native->encode(pass, signal);
}

const eacp::GPU::Buffer& GPUFFT::getReal() const noexcept
{
    return native->bins.real;
}

const eacp::GPU::Buffer& GPUFFT::getImaginary() const noexcept
{
    return native->bins.imaginary;
}

const eacp::GPU::Buffer& GPUFFT::getMagnitudes() const noexcept
{
    return native->magnitudes;
}

} // namespace MakeASound
