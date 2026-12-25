#include "PartitionedImpulseResponse.h"

#include "FFT.h"

#include <algorithm>
#include <bit>

namespace MakeASound::DSP
{
namespace
{
using Detail::PartitionLength;

constexpr auto largestFFTSize = 1 << 30;

int chooseBlockSize(int maxBlockSize, int blocksPerPartition) noexcept
{
    auto largestBlockSize = largestFFTSize / (blocksPerPartition + 1);

    if (maxBlockSize <= 0 || maxBlockSize > largestBlockSize)
        return 0;

    return FFT::getNextSupportedSize(maxBlockSize);
}

int countPartitions(int numSamples, int partitionSize) noexcept
{
    if (numSamples <= 0 || partitionSize <= 0)
        return 0;

    return (numSamples - 1) / partitionSize + 1;
}

int getMostOneBlockPartitions(int blockSize) noexcept
{
    constexpr auto perDoubling = 6;
    constexpr auto log2OfBlockSizeWithNone = 3;

    auto log2OfBlockSize = std::bit_width(static_cast<unsigned>(blockSize)) - 1;
    return perDoubling * (log2OfBlockSize - log2OfBlockSizeWithNone);
}

PartitionLength choosePartitionLength(int maxBlockSize, int responseLength) noexcept
{
    auto blockSize = FFT::getNextSupportedSize(maxBlockSize);
    auto numPartitions = countPartitions(responseLength, blockSize);

    return numPartitions > getMostOneBlockPartitions(blockSize)
               ? PartitionLength::ThreeBlocks
               : PartitionLength::OneBlock;
}
} // namespace

PartitionedImpulseResponse::PartitionedImpulseResponse(ConstChannel impulseResponse,
                                                       int maxBlockSize)
    : PartitionedImpulseResponse(
          impulseResponse,
          maxBlockSize,
          choosePartitionLength(maxBlockSize, impulseResponse.size()))
{
}

PartitionedImpulseResponse::PartitionedImpulseResponse(
    ConstChannel impulseResponse,
    int maxBlockSize,
    Detail::PartitionLength partitionLength)
    : blocksPerPartition(static_cast<int>(partitionLength))
    , blockSize(chooseBlockSize(maxBlockSize, blocksPerPartition))
{
    auto partitionSize = getPartitionSize();
    auto numPartitions = countPartitions(impulseResponse.size(), partitionSize);

    if (numPartitions == 0)
        return;

    auto fft = FFT {getFFTSize()};
    auto padded = Buffer {1, getFFTSize()};
    partitions = SpectrumBank {numPartitions, fft.getNumBins()};

    for (auto index = 0; index < numPartitions; ++index)
    {
        auto start = index * partitionSize;
        auto length = std::min(partitionSize, impulseResponse.size() - start);
        auto source = impulseResponse.subspan(start, length);

        padded.clear();
        std::copy(source.begin(), source.end(), padded[0].begin());
        fft.forward(padded[0], partitions[index]);
    }
}

} // namespace MakeASound::DSP
