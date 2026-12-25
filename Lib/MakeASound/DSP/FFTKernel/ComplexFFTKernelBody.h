#pragma once

// See "The FFT's vector kernel" in Docs/Invariants.md.

#include "FFTVector.h"

#include "../../Common/Math.h"

#include <array>
#include <cmath>

namespace MakeASound::DSP::Detail
{
namespace
{
constexpr auto valuesPerFFTQuarterTwiddles = 6;
constexpr auto halfRootInFFTEighths = 0.707106781186547524f;
constexpr auto maxFloatsPerFFTEighthsRow = 512;

struct FFTQuarters
{
    FFTQuarters(const FFTVector& a,
                const FFTVector& b,
                const FFTVector& c,
                const FFTVector& d) noexcept
    {
        auto evenSum = a + c;
        auto evenDifference = a - c;
        auto oddSum = b + d;
        auto oddDifference = b - d;

        bin0 = evenSum + oddSum;
        bin1 = evenDifference.minusQuarterTurnOf(oddDifference);
        bin2 = evenSum - oddSum;
        bin3 = evenDifference.plusQuarterTurnOf(oddDifference);
    }

    FFTVector bin0;
    FFTVector bin1;
    FFTVector bin2;
    FFTVector bin3;
};

struct FFTEighths
{
    FFTEighths(const FFTVector& a,
               const FFTVector& b,
               const FFTVector& c,
               const FFTVector& d,
               const FFTVector& e,
               const FFTVector& f,
               const FFTVector& g,
               const FFTVector& h) noexcept
    {
        const auto even = FFTQuarters {a, c, e, g};
        const auto odd = FFTQuarters {b, d, f, h};

        const auto scale = FFTLanes::broadcast(halfRootInFFTEighths);
        const auto turned1 = odd.bin1.minusQuarterTurnOf(odd.bin1);
        const auto turned3 = odd.bin3.plusQuarterTurnOf(odd.bin3);

        bin0 = even.bin0 + odd.bin0;
        bin1 = even.bin1.plusScaled(turned1, scale);
        bin2 = even.bin2.minusQuarterTurnOf(odd.bin2);
        bin3 = even.bin3.minusScaled(turned3, scale);
        bin4 = even.bin0 - odd.bin0;
        bin5 = even.bin1.minusScaled(turned1, scale);
        bin6 = even.bin2.plusQuarterTurnOf(odd.bin2);
        bin7 = even.bin3.plusScaled(turned3, scale);
    }

    FFTVector bin0;
    FFTVector bin1;
    FFTVector bin2;
    FFTVector bin3;
    FFTVector bin4;
    FFTVector bin5;
    FFTVector bin6;
    FFTVector bin7;
};

struct FFTQuarterTwiddles
{
    explicit FFTQuarterTwiddles(const float* values) noexcept
        : bin1(FFTVector::loadBroadcast(values))
        , bin2(FFTVector::loadBroadcast(values + 2))
        , bin3(FFTVector::loadBroadcast(values + 4))
    {
    }

    FFTVector bin1;
    FFTVector bin2;
    FFTVector bin3;
};

template <typename Source>
const float* splitVectorsIntoQuarters(const Source& source,
                                      const FFTPointers& target,
                                      const float* twiddles,
                                      int rowsPerQuarter,
                                      int columns) noexcept
{
    auto rowSize = columns * fftLanes;
    auto quarter = rowsPerQuarter * rowSize;

    for (auto offset = 0; offset < rowSize; offset += fftLanes)
    {
        auto from = source + offset;
        auto to = target + offset;

        auto split = FFTQuarters {FFTVector::load(from),
                                  FFTVector::load(from + quarter),
                                  FFTVector::load(from + 2 * quarter),
                                  FFTVector::load(from + 3 * quarter)};

        split.bin0.store(to);
        split.bin1.store(to + rowSize);
        split.bin2.store(to + 2 * rowSize);
        split.bin3.store(to + 3 * rowSize);
    }

    for (auto row = 1; row < rowsPerQuarter; ++row)
    {
        auto turns = FFTQuarterTwiddles {twiddles};
        twiddles += valuesPerFFTQuarterTwiddles;

        auto rowSource = source + row * rowSize;
        auto rowTarget = target + 4 * row * rowSize;

        for (auto offset = 0; offset < rowSize; offset += fftLanes)
        {
            auto from = rowSource + offset;
            auto to = rowTarget + offset;

            auto split = FFTQuarters {FFTVector::load(from),
                                      FFTVector::load(from + quarter),
                                      FFTVector::load(from + 2 * quarter),
                                      FFTVector::load(from + 3 * quarter)};

            split.bin0.store(to);
            (split.bin1 * turns.bin1).store(to + rowSize);
            (split.bin2 * turns.bin2).store(to + 2 * rowSize);
            (split.bin3 * turns.bin3).store(to + 3 * rowSize);
        }
    }

    return twiddles;
}

template <typename Source>
void finishVectorHalves(const Source& source,
                        const FFTPointers& target,
                        int columns) noexcept
{
    auto rowSize = columns * fftLanes;

    for (auto offset = 0; offset < rowSize; offset += fftLanes)
    {
        auto first = FFTVector::load(source + offset);
        auto second = FFTVector::load(source + offset + rowSize);

        (first + second).store(target + offset);
        (first - second).store(target + offset + rowSize);
    }
}

template <typename Source>
void finishVectorEighths(const Source& source,
                         const FFTPointers& target,
                         int columns) noexcept
{
    auto rowSize = columns * fftLanes;

    for (auto offset = 0; offset < rowSize; offset += fftLanes)
    {
        auto from = source + offset;
        auto to = target + offset;

        auto split = FFTEighths {FFTVector::load(from),
                                 FFTVector::load(from + rowSize),
                                 FFTVector::load(from + 2 * rowSize),
                                 FFTVector::load(from + 3 * rowSize),
                                 FFTVector::load(from + 4 * rowSize),
                                 FFTVector::load(from + 5 * rowSize),
                                 FFTVector::load(from + 6 * rowSize),
                                 FFTVector::load(from + 7 * rowSize)};

        split.bin0.store(to);
        split.bin1.store(to + rowSize);
        split.bin2.store(to + 2 * rowSize);
        split.bin3.store(to + 3 * rowSize);
        split.bin4.store(to + 4 * rowSize);
        split.bin5.store(to + 5 * rowSize);
        split.bin6.store(to + 6 * rowSize);
        split.bin7.store(to + 7 * rowSize);
    }
}

struct FFTBlock
{
    FFTVector get(int index) const noexcept
    {
        return {real[index], imaginary[index]};
    }

    void set(int index, const FFTVector& vector) noexcept
    {
        real[index] = vector.real;
        imaginary[index] = vector.imaginary;
    }

    std::array<FFTLanes, fftLanes> real;
    std::array<FFTLanes, fftLanes> imaginary;
};

template <int length, int columns>
inline void transformFFTBlock(FFTBlock& block, const float* twiddles) noexcept
{
    if constexpr (length == 8)
    {
        for (auto column = 0; column < columns; ++column)
        {
            auto split = FFTEighths {block.get(column),
                                     block.get(column + columns),
                                     block.get(column + 2 * columns),
                                     block.get(column + 3 * columns),
                                     block.get(column + 4 * columns),
                                     block.get(column + 5 * columns),
                                     block.get(column + 6 * columns),
                                     block.get(column + 7 * columns)};

            block.set(column, split.bin0);
            block.set(column + columns, split.bin1);
            block.set(column + 2 * columns, split.bin2);
            block.set(column + 3 * columns, split.bin3);
            block.set(column + 4 * columns, split.bin4);
            block.set(column + 5 * columns, split.bin5);
            block.set(column + 6 * columns, split.bin6);
            block.set(column + 7 * columns, split.bin7);
        }
    }
    else if constexpr (length >= 4)
    {
        constexpr auto rows = length / 4;
        constexpr auto quarter = rows * columns;

        auto source = block;

        for (auto row = 0; row < rows; ++row)
        {
            for (auto column = 0; column < columns; ++column)
            {
                auto from = row * columns + column;
                auto to = 4 * row * columns + column;

                auto split = FFTQuarters {source.get(from),
                                          source.get(from + quarter),
                                          source.get(from + 2 * quarter),
                                          source.get(from + 3 * quarter)};

                block.set(to, split.bin0);

                if (row == 0)
                {
                    block.set(to + columns, split.bin1);
                    block.set(to + 2 * columns, split.bin2);
                    block.set(to + 3 * columns, split.bin3);
                }
                else
                {
                    auto turns = FFTQuarterTwiddles {
                        twiddles + (row - 1) * valuesPerFFTQuarterTwiddles};

                    block.set(to + columns, split.bin1 * turns.bin1);
                    block.set(to + 2 * columns, split.bin2 * turns.bin2);
                    block.set(to + 3 * columns, split.bin3 * turns.bin3);
                }
            }
        }

        transformFFTBlock<rows, 4 * columns>(
            block, twiddles + (rows - 1) * valuesPerFFTQuarterTwiddles);
    }
}

template <typename Target>
void combineFFTLaneTransforms(const FFTPointers& laneTransforms,
                              const Target& target,
                              const float* blockTwiddles,
                              const float* twiddles,
                              int size) noexcept
{
    auto stride = size / fftLanes;

    for (auto bin = 0; bin < stride; bin += fftLanes)
    {
        auto block = FFTBlock {};

        for (auto lane = 0; lane < fftLanes; ++lane)
            block.set(lane,
                      FFTVector::load(laneTransforms + (bin + lane) * fftLanes));

        esimd::transpose(block.real);
        esimd::transpose(block.imaginary);

        for (auto lane = 1; lane < fftLanes; ++lane)
        {
            block.set(lane, block.get(lane) * FFTVector::load(twiddles));
            twiddles += 2 * fftLanes;
        }

        transformFFTBlock<fftLanes, 1>(block, blockTwiddles);

        for (auto lane = 0; lane < fftLanes; ++lane)
            block.get(lane).store(target + lane * stride + bin);
    }
}

int getFFTQuarterTwiddlesSize(int length) noexcept
{
    auto size = 0;

    for (; length >= 4; length /= 4)
        size += (length / 4 - 1) * valuesPerFFTQuarterTwiddles;

    return size;
}

int getComplexFFTTableSize(int size) noexcept
{
    auto numVectors = size / fftLanes;

    return getFFTQuarterTwiddlesSize(fftLanes)
           + getFFTQuarterTwiddlesSize(numVectors) + 2 * (fftLanes - 1) * numVectors;
}

float getFFTTwiddleReal(int index, int period) noexcept
{
    return static_cast<float>(std::cos(Math::twoPi<double> * index / period));
}

float getFFTTwiddleImaginary(int index, int period) noexcept
{
    return static_cast<float>(-std::sin(Math::twoPi<double> * index / period));
}

float* fillFFTQuarterTwiddles(int length, float* table) noexcept
{
    for (; length >= 4; length /= 4)
    {
        for (auto row = 1; row < length / 4; ++row)
        {
            for (auto bin = 1; bin < 4; ++bin)
            {
                *table++ = getFFTTwiddleReal(row * bin, length);
                *table++ = getFFTTwiddleImaginary(row * bin, length);
            }
        }
    }

    return table;
}

void fillComplexFFTTable(int size, float* table) noexcept
{
    auto numVectors = size / fftLanes;

    table = fillFFTQuarterTwiddles(fftLanes, table);
    table = fillFFTQuarterTwiddles(numVectors, table);

    for (auto firstBin = 0; firstBin < numVectors; firstBin += fftLanes)
    {
        for (auto lane = 1; lane < fftLanes; ++lane)
        {
            for (auto bin = 0; bin < fftLanes; ++bin)
            {
                table[bin] = getFFTTwiddleReal(lane * (firstBin + bin), size);
                table[bin + fftLanes] =
                    getFFTTwiddleImaginary(lane * (firstBin + bin), size);
            }

            table += 2 * fftLanes;
        }
    }
}

struct FFTVectorPasses
{
    bool isInEighths() const noexcept
    {
        return length == 8 && numVectors / 8 * fftLanes <= maxFloatsPerFFTEighthsRow;
    }

    bool isLast() const noexcept { return length <= 4 || isInEighths(); }

    template <typename Source>
    void run(const Source& source, const FFTPointers& target) noexcept
    {
        const auto wasLast = isLast();

        if (isInEighths())
            finishVectorEighths(source, target, columns);
        else if (length == 2)
            finishVectorHalves(source, target, columns);
        else
            twiddles = splitVectorsIntoQuarters(
                source, target, twiddles, length / 4, columns);

        columns *= 4;
        length = wasLast ? 1 : length / 4;
    }

    int numVectors = 0;
    const float* twiddles = nullptr;
    int length = numVectors;
    int columns = 1;
};

template <typename Source, typename Target>
void runComplexFFT(int size,
                   const float* table,
                   const Source& source,
                   const Target& target,
                   const FFTPointers& workspace,
                   const FFTPointers& scratch) noexcept
{
    const auto numVectors = size / fftLanes;
    const auto passTwiddles = table + getFFTQuarterTwiddlesSize(fftLanes);
    const auto laneTwiddles = passTwiddles + getFFTQuarterTwiddlesSize(numVectors);

    auto passes = FFTVectorPasses {numVectors, passTwiddles};
    passes.run(source, scratch);

    auto isInScratch = true;

    while (passes.length > 1)
    {
        auto isIntoScratch = passes.isLast() || !isInScratch;

        passes.run(isInScratch ? scratch : workspace,
                   isIntoScratch ? scratch : workspace);

        isInScratch = isIntoScratch;
    }

    combineFFTLaneTransforms(scratch, target, table, laneTwiddles, size);
}

void runForwardComplexFFT(int size,
                          const float* table,
                          const float* pairs,
                          float* real,
                          float* imaginary,
                          float* scratchReal,
                          float* scratchImaginary) noexcept
{
    const auto output = FFTPointers {real, imaginary};
    const auto scratch = FFTPointers {scratchReal, scratchImaginary};

    runComplexFFT(
        size, table, FFTRealImaginaryPairs {pairs}, output, output, scratch);
}

void runInverseComplexFFT(int size,
                          const float* table,
                          float* real,
                          float* imaginary,
                          float* pairs,
                          float* scratchReal,
                          float* scratchImaginary) noexcept
{
    const auto swapped = FFTPointers {imaginary, real};
    const auto scratch = FFTPointers {scratchReal, scratchImaginary};

    runComplexFFT(
        size, table, swapped, FFTImaginaryRealPairs {pairs}, swapped, scratch);
}
} // namespace

} // namespace MakeASound::DSP::Detail
