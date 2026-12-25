#include "BuildingBlocks.h"

#include "Measurement.h"
#include "Noise.h"
#include "Playback.h"

#include <MakeASound/DSP/FFTKernel/FFTKernel.h>

#include <cstdio>

namespace ConvolutionBench
{
namespace
{
constexpr auto smallestFFTSize = 64;
constexpr auto largestFFTSize = 4096;
constexpr auto repeatsPerPass = 64;

Timing measureTransforms(int size)
{
    const auto signal = makeNoise(size, inputSeed);
    auto result = std::vector<float>(signal.size());
    auto fft = MakeASound::DSP::FFT {size};
    auto spectrum = fft.makeSpectrum();

    return measure(
        [&]
        {
            for (auto repeat = 0; repeat < repeatsPerPass; ++repeat)
            {
                fft.forward(asChannel(signal), spectrum);
                fft.inverse(spectrum, asChannel(result));
            }

            consume(result.back());
        });
}

Timing measureMultiplyAdd(int size)
{
    const auto signal = makeNoise(size, inputSeed);
    auto fft = MakeASound::DSP::FFT {size};
    auto a = fft.makeSpectrum();
    auto b = fft.makeSpectrum();
    auto sum = fft.makeSpectrum();
    fft.forward(asChannel(signal), a);
    fft.forward(asChannel(signal), b);

    return measure(
        [&]
        {
            sum.clear();

            for (auto repeat = 0; repeat < repeatsPerPass; ++repeat)
                MakeASound::DSP::multiplyAdd(a, b, sum);

            consume(sum.getReal()[size / 2]);
        });
}

void printRow(const char* name, int size, const Timing& timing)
{
    std::printf("| %-12s | %5d | %9.1f | %9.1f |\n",
                name,
                size,
                timing.median / repeatsPerPass,
                timing.minimum / repeatsPerPass);
    std::fflush(stdout);
}
} // namespace

void printVectorWidth()
{
    auto lanes =
        MakeASound::DSP::Detail::chooseSpectrumKernel(largestFFTSize).minSize;
    auto bitsPerFloat = static_cast<int>(8 * sizeof(float));

    std::printf("SIMD width: %d-bit\n", lanes * bitsPerFloat);
}

void runBuildingBlocks()
{
    std::printf("\nBuilding blocks, ns per operation\n"
                "| operation    |   FFT |    median |       min |\n"
                "|---|---|---|---|\n");

    for (auto size = smallestFFTSize; size <= largestFFTSize; size *= 2)
        printRow("fwd+inv", size, measureTransforms(size));

    for (auto size = smallestFFTSize; size <= largestFFTSize; size *= 2)
        printRow("multiply-add", size, measureMultiplyAdd(size));
}

} // namespace ConvolutionBench
