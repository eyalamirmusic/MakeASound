#include "TwoStageImpulseResponse.h"

#include "FFT.h"

#include <algorithm>

namespace MakeASound::DSP
{
namespace
{
constexpr auto largestTailBlockSize = 1 << 29;

int roundUpBlockSize(int size) noexcept
{
    return FFT::getNextSupportedSize(std::min(size, largestTailBlockSize));
}

// The largest power of two up to the square root of the response's length in blocks.
int getDefaultHeadBlocks(int responseBlocks) noexcept
{
    constexpr auto fewest = 2;
    constexpr auto most = 32;

    auto headBlocks = fewest;

    while (headBlocks < most && 4 * headBlocks * headBlocks <= responseBlocks)
        headBlocks *= 2;

    return headBlocks;
}

int getDefaultMaxTailBlockSize(int maxBlockSize, int responseSize) noexcept
{
    auto blockSize = roundUpBlockSize(maxBlockSize);
    auto headBlocks = getDefaultHeadBlocks(responseSize / blockSize);

    return blockSize * std::min(headBlocks, largestTailBlockSize / blockSize);
}

int chooseTailBlockSize(int maxBlockSize, int maxTailBlockSize) noexcept
{
    return roundUpBlockSize(std::max(maxBlockSize, maxTailBlockSize));
}
} // namespace

TwoStageImpulseResponse::TwoStageImpulseResponse(ConstChannel impulseResponse,
                                                 int maxBlockSize)
    : TwoStageImpulseResponse(
          impulseResponse,
          maxBlockSize,
          getDefaultMaxTailBlockSize(maxBlockSize, impulseResponse.size()))
{
}

TwoStageImpulseResponse::TwoStageImpulseResponse(ConstChannel impulseResponse,
                                                 int maxBlockSize,
                                                 int maxTailBlockSize)
{
    auto tailBlockSize = chooseTailBlockSize(maxBlockSize, maxTailBlockSize);
    auto headLength = std::min(tailBlockSize, impulseResponse.size());

    head = std::make_shared<const PartitionedImpulseResponse>(
        impulseResponse.first(headLength), maxBlockSize);

    if (head->isEmpty() || headLength == impulseResponse.size())
        return;

    tail = std::make_shared<const PartitionedImpulseResponse>(
        impulseResponse.subspan(headLength), tailBlockSize);
}

} // namespace MakeASound::DSP
