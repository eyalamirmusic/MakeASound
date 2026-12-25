#include "Convolver.h"

#include <algorithm>
#include <utility>

namespace MakeASound::DSP
{
namespace
{
int getUsableFFTSize(const PartitionedImpulseResponse* response) noexcept
{
    return response == nullptr || response->isEmpty() ? 0 : response->getFFTSize();
}

constexpr auto fullSum = 0;
constexpr auto partialSum = 1;

int countSums(ConvolverLatency latency) noexcept
{
    return latency == ConvolverLatency::Zero ? 2 : 1;
}

void copySpectrum(const ConstSpectrumView& source,
                  const SpectrumView& target) noexcept
{
    auto real = source.getReal();
    auto imaginary = source.getImaginary();
    std::copy(real.begin(), real.end(), target.getReal().begin());
    std::copy(imaginary.begin(), imaginary.end(), target.getImaginary().begin());
}
} // namespace

Convolver::Convolver(ResponsePtr responseToUse, ConvolverLatency latencyModeToUse)
    : response(std::move(responseToUse))
    , latencyMode(latencyModeToUse)
    , blockSize(response == nullptr ? 0 : response->getBlockSize())
    , fft(getUsableFFTSize(response.get()))
{
    if (fft.getSize() == 0)
        return;

    spectrumKernel = Detail::chooseSpectrumKernel(fft.getNumBins());
    numPartitions = response->getNumPartitions();
    auto numWindows = response->getBlocksPerPartition() * numPartitions;

    history = SpectrumBank {numWindows, fft.getNumBins()};
    sums = SpectrumBank {countSums(latencyMode), fft.getNumBins()};
    window.setSize(1, fft.getSize());
    result.setSize(1, fft.getSize());
}

int Convolver::getLatency() const noexcept
{
    return latencyMode == ConvolverLatency::OneBlock ? blockSize : 0;
}

void Convolver::process(ConstChannel input, Channel output) noexcept
{
    if (!hasResponse() || input.size() != output.size())
    {
        output.fill(0.f);
        return;
    }

    for (auto start = 0; start < input.size();)
    {
        auto length = std::min(blockSize - numFilled, input.size() - start);

        processWithinBlock(input.subspan(start, length),
                           output.subspan(start, length));
        start += length;
    }
}

void Convolver::reset() noexcept
{
    history.clear();
    window.clear();
    result.clear();
    numFilled = 0;
    blockInPartition = 0;
    newestInRing = 0;
}

void Convolver::processWithinBlock(ConstChannel input, Channel output) noexcept
{
    addToWindow(input);

    if (latencyMode == ConvolverLatency::Zero)
        processWithoutLatency(output);
    else
        processWithLatency(output);

    numFilled += input.size();

    if (numFilled == blockSize)
        startNextBlock();
}

void Convolver::processWithoutLatency(Channel output) noexcept
{
    if (numFilled == 0)
        sumPartitionsFrom(1);

    auto newest = history[getHistorySlot(0)];
    fft.forward(window[0], newest);

    auto completesBlock = numFilled + output.size() == blockSize;
    auto total = sums[completesBlock ? fullSum : partialSum];

    if (!completesBlock)
        copySpectrum(sums[fullSum], total);

    addProduct(newest, response->getPartition(0), total);
    fft.inverse(total, result[0]);
    copyResultTo(output);
}

void Convolver::processWithLatency(Channel output) noexcept
{
    copyResultTo(output);

    if (numFilled + output.size() < blockSize)
        return;

    fft.forward(window[0], history[getHistorySlot(0)]);
    sumPartitionsFrom(0);
    fft.inverse(sums[fullSum], result[0]);
}

void Convolver::addToWindow(ConstChannel input) noexcept
{
    auto current = window[0].subspan(getCurrentBlockStart());
    std::copy(input.begin(), input.end(), current.begin() + numFilled);

    auto needsSilenceAhead = latencyMode == ConvolverLatency::Zero && numFilled == 0;

    if (needsSilenceAhead)
        current.subspan(input.size()).fill(0.f);
}

void Convolver::copyResultTo(Channel output) const noexcept
{
    auto* source = result.getChannelPointer(0) + getCurrentBlockStart() + numFilled;
    std::copy_n(source, output.size(), output.begin());
}

void Convolver::startNextBlock() noexcept
{
    auto* oldest = window.getChannelPointer(0);
    std::copy_n(oldest + blockSize, getCurrentBlockStart(), oldest);

    numFilled = 0;

    if (++blockInPartition < response->getBlocksPerPartition())
        return;

    blockInPartition = 0;
    newestInRing = (newestInRing == 0 ? numPartitions : newestInRing) - 1;
}

void Convolver::sumPartitionsFrom(int firstPartition) noexcept
{
    auto sum = sums[fullSum];
    sum.clear();

    for (auto index = firstPartition; index < numPartitions; ++index)
        addProduct(
            history[getHistorySlot(index)], response->getPartition(index), sum);
}

void Convolver::addProduct(const ConstSpectrumView& a,
                           const ConstSpectrumView& b,
                           const SpectrumView& sum) const noexcept
{
    spectrumKernel.multiplyAdd(fft.getNumBins(),
                               a.getReal().data(),
                               a.getImaginary().data(),
                               b.getReal().data(),
                               b.getImaginary().data(),
                               sum.getReal().data(),
                               sum.getImaginary().data());
}

int Convolver::getHistorySlot(int partitionsAgo) const noexcept
{
    auto slot = newestInRing + partitionsAgo;
    auto ringStart = blockInPartition * numPartitions;
    return ringStart + (slot < numPartitions ? slot : slot - numPartitions);
}

} // namespace MakeASound::DSP
