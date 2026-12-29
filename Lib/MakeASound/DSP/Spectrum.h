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

// Refers to bins held elsewhere, which must outlive it.
class SpectrumView
{
public:
    SpectrumView(Channel realToUse, Channel imaginaryToUse) noexcept
        : real(realToUse)
        , imaginary(imaginaryToUse)
    {
    }

    SpectrumView(Spectrum& spectrum) noexcept
        : SpectrumView(spectrum.getReal(), spectrum.getImaginary())
    {
    }

    int getNumBins() const noexcept { return real.size(); }
    Channel getReal() const noexcept { return real; }
    Channel getImaginary() const noexcept { return imaginary; }

    void clear() const noexcept
    {
        real.fill(0.f);
        imaginary.fill(0.f);
    }

private:
    Channel real;
    Channel imaginary;
};

// Refers to bins held elsewhere, which must outlive it.
class ConstSpectrumView
{
public:
    ConstSpectrumView(ConstChannel realToUse, ConstChannel imaginaryToUse) noexcept
        : real(realToUse)
        , imaginary(imaginaryToUse)
    {
    }

    ConstSpectrumView(const Spectrum& spectrum) noexcept
        : ConstSpectrumView(spectrum.getReal(), spectrum.getImaginary())
    {
    }

    ConstSpectrumView(const SpectrumView& view) noexcept
        : ConstSpectrumView(view.getReal(), view.getImaginary())
    {
    }

    int getNumBins() const noexcept { return real.size(); }
    ConstChannel getReal() const noexcept { return real; }
    ConstChannel getImaginary() const noexcept { return imaginary; }

private:
    ConstChannel real;
    ConstChannel imaginary;
};

// Allocation-free. Adds a * b to sum, bin by bin, or nothing if the bin counts differ.
void multiplyAdd(const ConstSpectrumView& a,
                 const ConstSpectrumView& b,
                 const SpectrumView& sum) noexcept;

// Allocation-free. Silent unless magnitudes holds getNumBins() values.
void getMagnitudes(const Spectrum& spectrum, Channel magnitudes) noexcept;

} // namespace MakeASound::DSP
