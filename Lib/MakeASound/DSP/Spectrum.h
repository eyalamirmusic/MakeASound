#pragma once

#include "../Audio/Buffer.h"

namespace MakeASound::DSP
{

// Bins from DC, at 0, to Nyquist, at getNumBins() - 1.
class Spectrum
{
public:
    Spectrum() noexcept = default;

    // Allocates, zeroed.
    explicit Spectrum(int numBinsToUse);

    int getNumBins() const noexcept { return bins.getNumSamples(); }

    Channel getReal() noexcept;
    ConstChannel getReal() const noexcept;
    Channel getImaginary() noexcept;
    ConstChannel getImaginary() const noexcept;

    void clear() noexcept { bins.clear(); }

private:
    Buffer bins;
};

// Allocation-free. Adds a * b to sum, bin by bin, or nothing if the bin counts differ.
void multiplyAdd(const Spectrum& a, const Spectrum& b, Spectrum& sum) noexcept;

// Allocation-free. Silent unless magnitudes holds getNumBins() values.
void getMagnitudes(const Spectrum& spectrum, Channel magnitudes) noexcept;

} // namespace MakeASound::DSP
