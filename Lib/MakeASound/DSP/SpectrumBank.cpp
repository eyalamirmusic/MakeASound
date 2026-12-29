#include "SpectrumBank.h"

#include <algorithm>

namespace MakeASound::DSP
{

SpectrumBank::SpectrumBank(int numSpectraToUse, int numBinsToUse)
    : numSpectra(std::max(0, numSpectraToUse))
    , numBins(std::max(0, numBinsToUse))
    , linesPerPart((numBins + binsPerLine - 1) / binsPerLine)
{
    lines.resize(getFirstLine(numSpectra));
}

void SpectrumBank::clear() noexcept
{
    std::fill(lines.begin(), lines.end(), Line {});
}

} // namespace MakeASound::DSP
