#pragma once

namespace MakeASound::DSP::Detail
{

struct ComplexFFTKernel
{
    // The smallest size it takes. Sizes are powers of two.
    int minSize = 0;

    int (*getTableSize)(int size) noexcept = nullptr;

    // Only the kernel that filled a table can read it.
    void (*fillTable)(int size, float* table) noexcept = nullptr;

    // Pairs hold a real part, then its imaginary one. Scratch arrays hold size values.
    void (*forward)(int size,
                    const float* table,
                    const float* pairs,
                    float* real,
                    float* imaginary,
                    float* scratchReal,
                    float* scratchImaginary) noexcept = nullptr;

    // Writes pairs, and overwrites real and imaginary.
    void (*inverse)(int size,
                    const float* table,
                    float* real,
                    float* imaginary,
                    float* pairs,
                    float* scratchReal,
                    float* scratchImaginary) noexcept = nullptr;
};

struct RealFFTKernel
{
    // The smallest lastBin that fills a vector. It takes smaller ones too.
    int minSize = 0;

    // lastBin is 1 or even. The targets may be the bins themselves.
    void (*combineMirroredBins)(int lastBin,
                                float scale,
                                const float* twiddleReal,
                                const float* twiddleImaginary,
                                const float* real,
                                const float* imaginary,
                                float* targetReal,
                                float* targetImaginary) noexcept = nullptr;
};

struct SpectrumKernel
{
    // The smallest bin count that fills a vector. It takes smaller ones too.
    int minSize = 0;

    void (*multiplyAdd)(int numBins,
                        const float* aReal,
                        const float* aImaginary,
                        const float* bReal,
                        const float* bImaginary,
                        float* sumReal,
                        float* sumImaginary) noexcept = nullptr;

    void (*getMagnitudes)(int numBins,
                          const float* real,
                          const float* imaginary,
                          float* magnitudes) noexcept = nullptr;
};

struct FFTKernel
{
    ComplexFFTKernel complexTransform;
    RealFFTKernel realPasses;
    SpectrumKernel spectrum;
};

// The widest whose minSize fits, or the baseline if none does.
const ComplexFFTKernel& chooseComplexFFTKernel(int size) noexcept;
const RealFFTKernel& chooseRealFFTKernel(int lastBin) noexcept;
const SpectrumKernel& chooseSpectrumKernel(int numBins) noexcept;

} // namespace MakeASound::DSP::Detail
