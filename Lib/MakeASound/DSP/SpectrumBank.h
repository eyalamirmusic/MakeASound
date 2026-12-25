#pragma once

#include "Spectrum.h"

namespace MakeASound::DSP
{

// Spectra of one size, in one block of memory. Each one's real and imaginary parts
// start on a 64-byte boundary, and moving the bank leaves its views valid.
class SpectrumBank
{
public:
    SpectrumBank() noexcept = default;

    // Allocates, zeroed.
    SpectrumBank(int numSpectraToUse, int numBinsToUse);

    bool isEmpty() const noexcept { return lines.empty(); }
    int getNumSpectra() const noexcept { return isEmpty() ? 0 : numSpectra; }

    SpectrumView operator[](int index) noexcept
    {
        auto* real = lines.data() + getFirstLine(index);
        return {getPart(real), getPart(real + linesPerPart)};
    }

    ConstSpectrumView operator[](int index) const noexcept
    {
        auto* real = lines.data() + getFirstLine(index);
        return {getPart(real), getPart(real + linesPerPart)};
    }

    void clear() noexcept;

private:
    static constexpr auto lineBytes = 64;
    static constexpr auto binsPerLine = lineBytes / static_cast<int>(sizeof(float));

    struct alignas(lineBytes) Line
    {
        float bins[binsPerLine];
    };

    int getFirstLine(int index) const noexcept { return 2 * linesPerPart * index; }

    Channel getPart(Line* line) const noexcept
    {
        return {reinterpret_cast<float*>(line), numBins};
    }

    ConstChannel getPart(const Line* line) const noexcept
    {
        return {reinterpret_cast<const float*>(line), numBins};
    }

    int numSpectra = 0;
    int numBins = 0;
    int linesPerPart = 0;
    Vector<Line> lines;
};

} // namespace MakeASound::DSP
