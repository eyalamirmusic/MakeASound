#include "FlacPriming.h"

#include <algorithm>
#include <bit>

namespace MakeASound::Files::Detail
{
namespace FlacPriming
{
class BitWriter
{
public:
    void write(std::uint32_t value, int numBits)
    {
        for (auto bit = numBits - 1; bit >= 0; --bit)
        {
            if (usedBits == 0)
                bytes.push_back(0);

            auto isSet = ((value >> bit) & 1u) != 0;

            if (isSet)
                bytes.back() |= (std::uint8_t) (0x80u >> usedBits);

            usedBits = (usedBits + 1) % 8;
        }
    }

    void padToByte() noexcept { usedBits = 0; }

    std::vector<std::uint8_t> bytes;

private:
    int usedBits = 0;
};

std::uint32_t crc(const std::vector<std::uint8_t>& bytes,
                  std::uint32_t polynomial,
                  int width) noexcept
{
    auto topBit = 1u << (width - 1);
    auto value = 0u;

    for (auto byte: bytes)
    {
        value ^= (std::uint32_t) byte << (width - 8);

        for (auto bit = 0; bit < 8; ++bit)
            value = (value & topBit) != 0 ? (value << 1) ^ polynomial : value << 1;
    }

    return value & ((topBit << 1) - 1u);
}

void writeHeader(BitWriter& frame, int numChannels, int blockFrames)
{
    constexpr auto syncWithVariableBlockSize = 0xfff9u;
    constexpr auto blockSizeIn16Bits = 7u;
    constexpr auto asInStreamInfo = 0u;
    constexpr auto firstSample = 0u;

    frame.write(syncWithVariableBlockSize, 16);
    frame.write(blockSizeIn16Bits, 4);
    frame.write(asInStreamInfo, 4);
    frame.write((std::uint32_t) (numChannels - 1), 4);
    frame.write(asInStreamInfo, 4);
    frame.write(firstSample, 8);
    frame.write((std::uint32_t) (blockFrames - 1), 16);
    frame.write(crc(frame.bytes, 0x07u, 8), 8);
}

void writeConstantSilence(BitWriter& frame, int bitDepth)
{
    constexpr auto constantSubframe = 0u;

    frame.write(constantSubframe, 8);
    frame.write(0u, bitDepth);
}

void writePartitionedSilence(BitWriter& frame, int partitionOrder)
{
    constexpr auto fixedSubframeOfOrder0 = 0x10u;
    constexpr auto riceCoding = 0u;
    constexpr auto unencodedPartition = 0xfu;
    constexpr auto noBitsPerSample = 0u;

    frame.write(fixedSubframeOfOrder0, 8);
    frame.write(riceCoding, 2);
    frame.write((std::uint32_t) partitionOrder, 4);

    for (auto partition = 0; partition < 1 << partitionOrder; ++partition)
    {
        frame.write(unencodedPartition, 4);
        frame.write(noBitsPerSample, 5);
    }
}

void appendFinished(std::vector<std::uint8_t>& stream, BitWriter& frame)
{
    frame.padToByte();
    frame.write(crc(frame.bytes, 0x8005u, 16), 16);
    stream.insert(stream.end(), frame.bytes.begin(), frame.bytes.end());
}
} // namespace FlacPriming

std::vector<std::uint8_t>
    makeFlacPrimingFrames(int numChannels, int bitDepth, int maxBlockFrames)
{
    using namespace FlacPriming;

    constexpr auto highestPartitionOrder = 15;
    auto partitionOrder = std::min(std::bit_width((unsigned int) maxBlockFrames) - 1,
                                   highestPartitionOrder);

    auto largest = BitWriter {};
    auto mostPartitions = BitWriter {};
    writeHeader(largest, numChannels, maxBlockFrames);
    writeHeader(mostPartitions, numChannels, 1 << partitionOrder);

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        writeConstantSilence(largest, bitDepth);
        writePartitionedSilence(mostPartitions, partitionOrder);
    }

    auto stream = std::vector<std::uint8_t>();
    appendFinished(stream, largest);
    appendFinished(stream, mostPartitions);
    return stream;
}
} // namespace MakeASound::Files::Detail
