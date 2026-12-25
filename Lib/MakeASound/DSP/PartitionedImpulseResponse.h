#pragma once

#include "SpectrumBank.h"

namespace MakeASound::DSP
{

namespace Detail
{
enum class PartitionLength
{
    OneBlock = 1,
    ThreeBlocks = 3
};
} // namespace Detail

// An impulse response prepared for Convolver. One instance can serve several threads
// at once.
class PartitionedImpulseResponse
{
public:
    // Allocates. Blocks hold maxBlockSize samples, rounded up to a power of two.
    // Without samples or a positive block size, every convolution is silent.
    PartitionedImpulseResponse(ConstChannel impulseResponse, int maxBlockSize);

    // For tests and benchmarks: the same results at another cost.
    PartitionedImpulseResponse(ConstChannel impulseResponse,
                               int maxBlockSize,
                               Detail::PartitionLength partitionLength);

    bool isEmpty() const noexcept { return partitions.isEmpty(); }
    int getNumPartitions() const noexcept { return partitions.getNumSpectra(); }

    // The samples that Convolver takes in between two transforms.
    int getBlockSize() const noexcept { return blockSize; }
    int getBlocksPerPartition() const noexcept { return blocksPerPartition; }

    // The samples of the response that each partition holds.
    int getPartitionSize() const noexcept { return blocksPerPartition * blockSize; }
    int getFFTSize() const noexcept { return getPartitionSize() + blockSize; }

    ConstSpectrumView getPartition(int index) const noexcept
    {
        return partitions[index];
    }

private:
    int blocksPerPartition = 1;
    int blockSize = 0;
    SpectrumBank partitions;
};

} // namespace MakeASound::DSP
