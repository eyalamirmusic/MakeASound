#include <MakeASound/DSP/MakeASoundDSP.h>

#include <ESIMD/KernelTiers.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <type_traits>
#include <utility>
#include <vector>

namespace FFTTests
{
using namespace nano;

using MakeASound::Channel;
using MakeASound::ConstChannel;
using MakeASound::DSP::FFT;
using MakeASound::DSP::getMagnitudes;
using MakeASound::DSP::multiplyAdd;
using MakeASound::DSP::Spectrum;
using MakeASound::DSP::SpectrumBank;

namespace
{
using Signal = std::vector<float>;
using Complex = std::complex<double>;

constexpr auto largestExhaustiveSize = 4096;
constexpr auto largestTestedBinCount = 50;
constexpr auto largeSize = 1 << 20;
constexpr auto maxSupportedSize = 1 << 30;
constexpr auto epsilon = static_cast<double>(std::numeric_limits<float>::epsilon());
constexpr auto marker = 7.f;

const auto unsupportedSizes = std::vector<int> {std::numeric_limits<int>::min(),
                                                -8,
                                                -1,
                                                0,
                                                1,
                                                3,
                                                6,
                                                1000,
                                                1025,
                                                maxSupportedSize + 1};

std::vector<int> testedSizes()
{
    auto sizes = std::vector<int> {};

    for (auto size = 2; size <= largestExhaustiveSize; size *= 2)
        sizes.push_back(size);

    sizes.push_back(largeSize);
    return sizes;
}

Signal makeSignal(int size, float value = 0.f)
{
    return Signal(static_cast<std::size_t>(size), value);
}

Signal makeNoise(int size, unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto signal = makeSignal(size);

    for (auto& sample: signal)
        sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return signal;
}

double binRadiansPerSample(int bin, int size)
{
    return 2.0 * std::numbers::pi * bin / size;
}

class ExactTransform
{
public:
    explicit ExactTransform(ConstChannel signalToUse)
        : signal(signalToUse)
    {
        for (auto step = 0; step < signal.size(); ++step)
            turns.push_back(
                std::polar(1.0, -binRadiansPerSample(step, signal.size())));
    }

    Complex at(int bin) const
    {
        auto sum = Complex {};
        auto step = std::int64_t {0};

        for (auto sample: signal)
        {
            sum +=
                static_cast<double>(sample) * turns[static_cast<std::size_t>(step)];
            step = (step + bin) % signal.size();
        }

        return sum;
    }

private:
    ConstChannel signal;
    std::vector<Complex> turns;
};

Complex getBin(const Spectrum& spectrum, int bin)
{
    return {spectrum.getReal()[bin], spectrum.getImaginary()[bin]};
}

void setBin(Spectrum& spectrum, int bin, float real, float imaginary)
{
    spectrum.getReal()[bin] = real;
    spectrum.getImaginary()[bin] = imaginary;
}

void fill(Spectrum& spectrum, float value)
{
    spectrum.getReal().fill(value);
    spectrum.getImaginary().fill(value);
}

bool holdsOnly(ConstChannel values, float expected)
{
    return std::ranges::all_of(values,
                               [&](float value) { return value == expected; });
}

bool holdsOnly(const Spectrum& spectrum, float expected)
{
    return holdsOnly(spectrum.getReal(), expected)
           && holdsOnly(spectrum.getImaginary(), expected);
}

double largestDifference(ConstChannel first, ConstChannel second)
{
    auto largest = 0.0;

    for (auto i = 0; i < first.size(); ++i)
        largest =
            std::max(largest, std::abs(static_cast<double>(first[i]) - second[i]));

    return largest;
}

double sampleTolerance(int size)
{
    return epsilon * (std::log2(size) + 1.0);
}

double binTolerance(int size)
{
    return sampleTolerance(size) * std::sqrt(size);
}

Spectrum transform(ConstChannel signal)
{
    auto fft = FFT {signal.size()};
    auto spectrum = fft.makeSpectrum();
    fill(spectrum, marker);
    fft.forward(signal, spectrum);
    return spectrum;
}

bool hasRealEdges(const Spectrum& spectrum)
{
    return spectrum.getImaginary().front() == 0.f
           && spectrum.getImaginary().back() == 0.f;
}

int oddCheckedBinStep(int size)
{
    return size <= largestExhaustiveSize ? 1 : size / 128 + 1;
}

double largestError(const Spectrum& spectrum, const ExactTransform& exact, int step)
{
    auto largest = 0.0;

    for (auto bin = 0; bin < spectrum.getNumBins(); bin += step)
        largest = std::max(largest, std::abs(getBin(spectrum, bin) - exact.at(bin)));

    auto nyquist = spectrum.getNumBins() - 1;
    return std::max(largest,
                    std::abs(getBin(spectrum, nyquist) - exact.at(nyquist)));
}

auto tForward = test("FFT/forwardMatchesTheExactTransform") = []
{
    for (auto size: testedSizes())
    {
        auto signal = makeNoise(size, static_cast<unsigned>(size));
        auto spectrum = transform(signal);
        auto exact = ExactTransform {signal};

        check(spectrum.getNumBins() == size / 2 + 1);
        check(largestError(spectrum, exact, oddCheckedBinStep(size))
              <= binTolerance(size));
        check(hasRealEdges(spectrum));
    }
};

auto tRoundTrip = test("FFT/inverseUndoesForward") = []
{
    for (auto size: testedSizes())
    {
        auto fft = FFT {size};
        auto signal = makeNoise(size, static_cast<unsigned>(size) + 1);
        auto result = makeSignal(size, marker);
        auto spectrum = fft.makeSpectrum();

        fft.forward(signal, spectrum);
        fft.inverse(spectrum, result);

        check(largestDifference(signal, result) <= sampleTolerance(size));
    }
};

auto tReuse = test("FFT/repeatedTransformsGiveIdenticalResults") = []
{
    constexpr auto size = 64;

    auto fft = FFT {size};
    auto signal = makeNoise(size, 1);
    auto other = makeNoise(size, 2);
    auto first = fft.makeSpectrum();
    auto second = fft.makeSpectrum();

    fft.forward(signal, first);
    fft.forward(other, second);
    fft.inverse(second, other);
    fft.forward(signal, second);

    check(largestDifference(first.getReal(), second.getReal()) == 0.0);
    check(largestDifference(first.getImaginary(), second.getImaginary()) == 0.0);
};

auto tImpulse = test("FFT/impulseIsFlat") = []
{
    for (auto size: testedSizes())
    {
        auto signal = makeSignal(size);
        signal.front() = 1.f;

        auto spectrum = transform(signal);

        check(holdsOnly(spectrum.getReal(), 1.f));
        check(holdsOnly(spectrum.getImaginary(), 0.f));
    }
};

auto tDC = test("FFT/constantLandsInTheFirstBin") = []
{
    for (auto size: testedSizes())
    {
        auto signal = makeSignal(size, 1.f);
        auto spectrum = transform(signal);

        check(getBin(spectrum, 0) == Complex {static_cast<double>(size)});

        setBin(spectrum, 0, 0.f, 0.f);
        check(holdsOnly(spectrum, 0.f));
    }
};

auto tNyquist = test("FFT/alternationLandsInTheLastBin") = []
{
    for (auto size: testedSizes())
    {
        auto signal = makeSignal(size, 1.f);

        for (auto i = std::size_t {1}; i < signal.size(); i += 2)
            signal[i] = -1.f;

        auto spectrum = transform(signal);
        auto nyquist = spectrum.getNumBins() - 1;

        check(getBin(spectrum, nyquist) == Complex {static_cast<double>(size)});

        setBin(spectrum, nyquist, 0.f, 0.f);
        check(holdsOnly(spectrum, 0.f));
    }
};

void checkOnlyBin(const Spectrum& spectrum, int expectedBin, Complex expected)
{
    auto size = 2 * (spectrum.getNumBins() - 1);

    for (auto bin = 0; bin < spectrum.getNumBins(); ++bin)
    {
        auto wanted = bin == expectedBin ? expected : Complex {};
        check(std::abs(getBin(spectrum, bin) - wanted) <= binTolerance(size));
    }
}

auto tTones = test("FFT/toneOnABinLandsInThatBinAlone") = []
{
    constexpr auto size = 256;

    for (auto bin: {1, 5, 63, 64, 65, 127})
    {
        auto cosine = makeSignal(size);
        auto sine = makeSignal(size);

        for (auto i = 0; i < size; ++i)
        {
            auto angle = binRadiansPerSample(bin, size) * i;
            cosine[static_cast<std::size_t>(i)] =
                static_cast<float>(std::cos(angle));
            sine[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(angle));
        }

        checkOnlyBin(transform(cosine), bin, {size / 2, 0.0});
        checkOnlyBin(transform(sine), bin, {0.0, -size / 2});
    }
};

auto tInverseEdges = test("FFT/inverseIgnoresTheImaginaryEdges") = []
{
    for (auto size: {2, 4, 8, 256})
    {
        auto fft = FFT {size};
        auto signal = makeNoise(size, 3);
        auto spectrum = transform(signal);
        auto expected = makeSignal(size);
        auto result = makeSignal(size, marker);

        fft.inverse(spectrum, expected);
        spectrum.getImaginary().front() = marker;
        spectrum.getImaginary().back() = -marker;
        fft.inverse(spectrum, result);

        check(result == expected);
    }
};

auto tInverseSource = test("FFT/inverseLeavesTheSpectrumAsItWas") = []
{
    constexpr auto size = 128;

    auto signal = makeNoise(size, 4);
    auto spectrum = transform(signal);
    auto untouched = transform(signal);
    auto result = makeSignal(size);

    FFT {size}.inverse(spectrum, result);

    check(largestDifference(spectrum.getReal(), untouched.getReal()) == 0.0);
    check(largestDifference(spectrum.getImaginary(), untouched.getImaginary())
          == 0.0);
};

auto tSupportedSizes = test("FFT/supportsPowersOfTwo") = []
{
    for (auto exponent = 1; exponent <= 30; ++exponent)
        check(FFT::isSupportedSize(1 << exponent));

    for (auto size: unsupportedSizes)
        check(!FFT::isSupportedSize(size));

    check(!FFT::isSupportedSize(std::numeric_limits<int>::max()));
};

auto tNextSize = test("FFT/nextSupportedSizeRoundsUp") = []
{
    for (auto size: {std::numeric_limits<int>::min(), -1, 0, 1, 2})
        check(FFT::getNextSupportedSize(size) == 2);

    check(FFT::getNextSupportedSize(3) == 4);
    check(FFT::getNextSupportedSize(4) == 4);
    check(FFT::getNextSupportedSize(5) == 8);
    check(FFT::getNextSupportedSize(1000) == 1024);
    check(FFT::getNextSupportedSize(1024) == 1024);
    check(FFT::getNextSupportedSize(1025) == 2048);
    check(FFT::getNextSupportedSize(maxSupportedSize / 2 + 1) == maxSupportedSize);
    check(FFT::getNextSupportedSize(maxSupportedSize) == maxSupportedSize);
};

auto tNoNextSize = test("FFT/noSupportedSizeAboveTheLargest") = []
{
    check(FFT::getNextSupportedSize(maxSupportedSize + 1) == 0);
    check(FFT::getNextSupportedSize(std::numeric_limits<int>::max()) == 0);
};

auto tUnsupported = test("FFT/unsupportedSizeIsSilent") = []
{
    for (auto size: unsupportedSizes)
    {
        auto fft = FFT {size};

        check(fft.getSize() == 0);
        check(fft.getNumBins() == 0);
        check(fft.makeSpectrum().getNumBins() == 0);

        auto signal = makeSignal(8, marker);
        auto spectrum = Spectrum {5};
        fill(spectrum, marker);

        fft.forward(signal, spectrum);
        check(holdsOnly(spectrum, 0.f));

        fill(spectrum, marker);
        fft.inverse(spectrum, signal);
        check(holdsOnly(signal, 0.f));

        auto empty = fft.makeSpectrum();
        fft.forward({}, empty);
        fft.inverse(empty, {});
        check(empty.getNumBins() == 0);
    }
};

struct Shape
{
    int signalSize = 0;
    int numBins = 0;
};

auto tMismatch = test("FFT/mismatchedSizesAreSilent") = []
{
    constexpr auto size = 16;
    constexpr auto numBins = 9;
    constexpr Shape mismatches[] = {{size - 1, numBins},
                                    {size + 1, numBins},
                                    {0, numBins},
                                    {size, numBins - 1},
                                    {size, numBins + 1},
                                    {size, 0},
                                    {2 * size, 2 * size / 2 + 1}};

    auto fft = FFT {size};
    check(fft.getSize() == size);
    check(fft.getNumBins() == numBins);

    for (auto shape: mismatches)
    {
        auto signal = makeSignal(shape.signalSize, marker);
        auto spectrum = Spectrum {shape.numBins};
        fill(spectrum, marker);

        fft.forward(signal, spectrum);
        check(holdsOnly(spectrum, 0.f));
        check(holdsOnly(signal, marker));

        fill(spectrum, marker);
        fft.inverse(spectrum, signal);
        check(holdsOnly(signal, 0.f));
        check(holdsOnly(spectrum, marker));
    }
};

auto tMove = test("FFT/movingCarriesTheTransform") = []
{
    static_assert(!std::is_copy_constructible_v<FFT>);
    static_assert(std::is_nothrow_move_constructible_v<FFT>);
    static_assert(std::is_nothrow_move_assignable_v<FFT>);

    constexpr auto size = 32;

    auto source = FFT {size};
    auto moved = std::move(source);
    auto signal = makeNoise(size, 5);
    auto spectrum = moved.makeSpectrum();
    auto expected = transform(signal);

    moved.forward(signal, spectrum);

    check(source.getSize() == 0);
    check(moved.getSize() == size);
    check(largestDifference(spectrum.getReal(), expected.getReal()) == 0.0);

    source.forward(signal, spectrum);
    check(holdsOnly(spectrum, 0.f));
};

void addCircularConvolution(const Signal& a, const Signal& b, Signal& sum)
{
    for (auto i = std::size_t {0}; i < a.size(); ++i)
        for (auto j = std::size_t {0}; j < b.size(); ++j)
            sum[(i + j) % sum.size()] += a[i] * b[j];
}

auto tMultiplyAdd = test("Spectrum/multiplyAddSumsCircularConvolutions") = []
{
    constexpr auto size = 64;
    constexpr auto tolerance = 1.0e-5;

    auto fft = FFT {size};
    auto sum = fft.makeSpectrum();
    auto expected = makeSignal(size);
    auto result = makeSignal(size);

    for (auto pair = 0u; pair < 3; ++pair)
    {
        auto a = makeNoise(size, 10 + 2 * pair);
        auto b = makeNoise(size, 11 + 2 * pair);

        addCircularConvolution(a, b, expected);
        multiplyAdd(transform(a), transform(b), sum);
        fft.inverse(sum, result);

        check(largestDifference(result, expected) <= tolerance);
    }
};

auto tMultiplyAddValues = test("Spectrum/multiplyAddMultipliesEachBin") = []
{
    auto a = Spectrum {2};
    auto b = Spectrum {2};
    auto sum = Spectrum {2};

    setBin(a, 0, 1.f, 2.f);
    setBin(b, 0, 3.f, 4.f);
    setBin(sum, 0, 100.f, 200.f);
    setBin(a, 1, 5.f, 0.f);
    setBin(b, 1, 0.f, 6.f);

    multiplyAdd(a, b, sum);

    check(getBin(sum, 0) == Complex {95.0, 210.0});
    check(getBin(sum, 1) == Complex {0.0, 30.0});
};

auto tMultiplyAddMismatch =
    test("Spectrum/multiplyAddLeavesAMismatchedSumUntouched") = []
{
    constexpr Shape operands[] = {{4, 5}, {5, 4}, {4, 4}, {0, 5}, {6, 6}};

    for (auto [aBins, bBins]: operands)
    {
        auto a = Spectrum {aBins};
        auto b = Spectrum {bBins};
        auto sum = Spectrum {5};
        fill(a, 1.f);
        fill(b, 1.f);
        fill(sum, marker);

        multiplyAdd(a, b, sum);
        check(holdsOnly(sum, marker));
    }
};

bool startsACacheLine(ConstChannel values)
{
    return reinterpret_cast<std::uintptr_t>(values.data()) % 64 == 0;
}

auto tBankLayout = test("Spectrum/bankAlignsAndSeparatesItsSpectra") = []
{
    constexpr auto numSpectra = 5;

    for (auto numBins: {1, 2, 16, 17, 33, 65, 1025})
    {
        auto bank = SpectrumBank {numSpectra, numBins};
        check(bank.getNumSpectra() == numSpectra);

        for (auto index = 0; index < numSpectra; ++index)
        {
            auto spectrum = bank[index];
            check(spectrum.getNumBins() == numBins);
            check(startsACacheLine(spectrum.getReal()));
            check(startsACacheLine(spectrum.getImaginary()));
            check(holdsOnly(spectrum.getReal(), 0.f));
            check(holdsOnly(spectrum.getImaginary(), 0.f));

            spectrum.getReal().fill(static_cast<float>(index + 1));
            spectrum.getImaginary().fill(static_cast<float>(-index - 1));
        }

        for (auto index = 0; index < numSpectra; ++index)
        {
            auto value = static_cast<float>(index + 1);
            check(holdsOnly(bank[index].getReal(), value));
            check(holdsOnly(bank[index].getImaginary(), -value));
        }

        bank.clear();
        check(holdsOnly(bank[numSpectra - 1].getImaginary(), 0.f));
    }
};

auto tBankMove = test("Spectrum/movingABankKeepsItsViewsValid") = []
{
    auto source = SpectrumBank {3, 33};
    auto view = source[2];
    view.getReal().fill(marker);

    auto constructed = SpectrumBank {std::move(source)};
    auto moved = SpectrumBank {1, 5};
    moved = std::move(constructed);

    check(source.isEmpty());
    check(source.getNumSpectra() == 0);
    check(constructed.getNumSpectra() == 0);
    check(moved.getNumSpectra() == 3);
    check(moved[2].getReal().data() == view.getReal().data());
    check(holdsOnly(view.getReal(), marker));
};

auto tMagnitudes = test("Spectrum/magnitudesCombineBothParts") = []
{
    auto spectrum = Spectrum {4};
    setBin(spectrum, 0, -2.f, 0.f);
    setBin(spectrum, 1, 3.f, -4.f);
    setBin(spectrum, 2, 0.f, 5.f);

    auto magnitudes = makeSignal(4, marker);
    getMagnitudes(spectrum, magnitudes);

    check(magnitudes == Signal {2.f, 5.f, 5.f, 0.f});
};

Spectrum makeNoiseSpectrum(int numBins, unsigned seed)
{
    auto spectrum = Spectrum {numBins};
    std::ranges::copy(makeNoise(numBins, seed), spectrum.getReal().begin());
    std::ranges::copy(makeNoise(numBins, seed + 1), spectrum.getImaginary().begin());
    return spectrum;
}

auto tMultiplyAddCounts =
    test("Spectrum/multiplyAddCoversEveryBinOfAnyBinCount") = []
{
    for (auto numBins = 1; numBins <= largestTestedBinCount; ++numBins)
    {
        auto a = makeNoiseSpectrum(numBins, 20);
        auto b = makeNoiseSpectrum(numBins, 30);
        auto sum = makeNoiseSpectrum(numBins, 40);
        auto before = makeNoiseSpectrum(numBins, 40);

        multiplyAdd(a, b, sum);

        for (auto bin = 0; bin < numBins; ++bin)
        {
            auto expected = getBin(before, bin) + getBin(a, bin) * getBin(b, bin);
            check(std::abs(getBin(sum, bin) - expected) <= 4.0 * epsilon);
        }
    }
};

auto tMagnitudesCounts = test("Spectrum/magnitudesCoverEveryBinOfAnyBinCount") = []
{
    for (auto numBins = 1; numBins <= largestTestedBinCount; ++numBins)
    {
        auto spectrum = makeNoiseSpectrum(numBins, 50);
        auto magnitudes = makeSignal(numBins + 1, marker);

        getMagnitudes(spectrum, Channel {magnitudes}.first(numBins));

        for (auto bin = 0; bin < numBins; ++bin)
        {
            auto magnitude =
                static_cast<double>(magnitudes[static_cast<std::size_t>(bin)]);
            check(std::abs(magnitude - std::abs(getBin(spectrum, bin)))
                  <= 2.0 * epsilon);
        }

        check(magnitudes.back() == marker);
    }
};

using Kernel = MakeASound::DSP::Detail::FFTKernel;

constexpr auto largestDenselyCheckedKernelSize = 1024;
constexpr auto largestKernelSize = 32768;

Signal makePairs(ConstChannel real, ConstChannel imaginary)
{
    auto pairs = Signal {};

    for (auto i = 0; i < real.size(); ++i)
    {
        pairs.push_back(real[i]);
        pairs.push_back(imaginary[i]);
    }

    return pairs;
}

void checkComplexTransform(const Kernel& kernel, int size)
{
    const auto& operations = kernel.complexTransform;
    auto real = makeNoise(size, static_cast<unsigned>(size));
    auto imaginary = makeNoise(size, static_cast<unsigned>(size) + 1);
    auto pairs = makePairs(real, imaginary);

    auto table = makeSignal(operations.getTableSize(size) + 1, marker);
    operations.fillTable(size, table.data());
    check(table.back() == marker);

    auto spectrum = Spectrum {size};
    auto scratch = Spectrum {size};

    operations.forward(size,
                       table.data(),
                       pairs.data(),
                       spectrum.getReal().data(),
                       spectrum.getImaginary().data(),
                       scratch.getReal().data(),
                       scratch.getImaginary().data());

    auto exactReal = ExactTransform {real};
    auto exactImaginary = ExactTransform {imaginary};
    auto step = size <= largestDenselyCheckedKernelSize ? 1 : size / 128 + 1;
    auto largest = 0.0;

    for (auto bin = 0; bin < size; bin += step)
    {
        auto exact = exactReal.at(bin) + Complex {0.0, 1.0} * exactImaginary.at(bin);
        largest = std::max(largest, std::abs(getBin(spectrum, bin) - exact));
    }

    check(largest <= 2.0 * binTolerance(size));

    auto result = makeSignal(2 * size, marker);

    operations.inverse(size,
                       table.data(),
                       spectrum.getReal().data(),
                       spectrum.getImaginary().data(),
                       result.data(),
                       scratch.getReal().data(),
                       scratch.getImaginary().data());

    for (auto& value: result)
        value /= static_cast<float>(size);

    check(largestDifference(pairs, result) <= 2.0 * sampleTolerance(size));
}

void checkComplexTransforms(const Kernel& kernel)
{
    for (auto size = kernel.complexTransform.minSize; size <= largestKernelSize;
         size *= 2)
        checkComplexTransform(kernel, size);
}

void combineMirroredBins(const Kernel& kernel,
                         float scale,
                         const Spectrum& twiddles,
                         const Spectrum& source,
                         Spectrum& target)
{
    kernel.realPasses.combineMirroredBins(source.getNumBins() - 1,
                                          scale,
                                          twiddles.getReal().data(),
                                          twiddles.getImaginary().data(),
                                          source.getReal().data(),
                                          source.getImaginary().data(),
                                          target.getReal().data(),
                                          target.getImaginary().data());
}

void checkRealPasses(const Kernel& kernel, int lastBin)
{
    constexpr auto scale = 0.25f;
    constexpr auto tolerance = 8.0 * epsilon;

    auto twiddles = makeNoiseSpectrum(lastBin / 2 + 1, 80);
    auto source = makeNoiseSpectrum(lastBin + 1, 90);
    auto separate = Spectrum {lastBin + 1};
    auto inPlace = makeNoiseSpectrum(lastBin + 1, 90);

    combineMirroredBins(kernel, scale, twiddles, source, separate);
    combineMirroredBins(kernel, scale, twiddles, inPlace, inPlace);

    for (auto bin = 0; bin <= lastBin / 2; ++bin)
    {
        auto mirror = lastBin - bin;
        auto first = getBin(source, bin);
        auto second = std::conj(getBin(source, mirror));
        auto sum = (first + second) * static_cast<double>(scale);
        auto turned = (first - second) * getBin(twiddles, bin);

        for (const auto* result: {&separate, &inPlace})
        {
            if (bin != mirror)
                check(std::abs(getBin(*result, bin) - (sum + turned)) <= tolerance);

            check(std::abs(getBin(*result, mirror) - std::conj(sum - turned))
                  <= tolerance);
        }
    }
}

void checkRealPasses(const Kernel& kernel)
{
    checkRealPasses(kernel, 1);

    for (auto lastBin = 2; lastBin <= 2 * largestTestedBinCount; lastBin += 2)
        checkRealPasses(kernel, lastBin);
}

void checkMultiplyAdd(const Kernel& kernel)
{
    for (auto numBins = 1; numBins <= largestTestedBinCount; ++numBins)
    {
        auto a = makeNoiseSpectrum(numBins, 20);
        auto b = makeNoiseSpectrum(numBins, 30);
        auto sum = makeNoiseSpectrum(numBins, 40);
        auto before = makeNoiseSpectrum(numBins, 40);

        kernel.spectrum.multiplyAdd(numBins,
                                    a.getReal().data(),
                                    a.getImaginary().data(),
                                    b.getReal().data(),
                                    b.getImaginary().data(),
                                    sum.getReal().data(),
                                    sum.getImaginary().data());

        for (auto bin = 0; bin < numBins; ++bin)
        {
            auto expected = getBin(before, bin) + getBin(a, bin) * getBin(b, bin);
            check(std::abs(getBin(sum, bin) - expected) <= 4.0 * epsilon);
        }
    }
}

void checkMagnitudes(const Kernel& kernel)
{
    for (auto numBins = 1; numBins <= largestTestedBinCount; ++numBins)
    {
        auto spectrum = makeNoiseSpectrum(numBins, 50);
        auto magnitudes = makeSignal(numBins + 1, marker);

        kernel.spectrum.getMagnitudes(numBins,
                                      spectrum.getReal().data(),
                                      spectrum.getImaginary().data(),
                                      magnitudes.data());

        for (auto bin = 0; bin < numBins; ++bin)
        {
            auto magnitude =
                static_cast<double>(magnitudes[static_cast<std::size_t>(bin)]);
            check(std::abs(magnitude - std::abs(getBin(spectrum, bin)))
                  <= 2.0 * epsilon);
        }

        check(magnitudes.back() == marker);
    }
}

auto tKernelCount = test("FFT/avx2KernelIsRunnableWhereSupported") = []
{
    auto hasAvx2Kernel =
        MAKEASOUND_HAS_AVX2_FFT_KERNEL != 0 && esimd::cpu::hasAvx2Fma();

    check(esimd::runnableKernels<Kernel>().size() == (hasAvx2Kernel ? 2 : 1));
};

auto tKernelTransforms = test("FFT/everyRunnableKernelTransforms") = []
{
    for (const auto& kernel: esimd::runnableKernels<Kernel>())
        checkComplexTransforms(kernel);
};

auto tKernelRealPasses = test("FFT/everyRunnableKernelCombinesMirroredBins") = []
{
    for (const auto& kernel: esimd::runnableKernels<Kernel>())
        checkRealPasses(kernel);
};

auto tKernelMultiplyAdd = test("Spectrum/everyRunnableKernelMultipliesAndAdds") = []
{
    for (const auto& kernel: esimd::runnableKernels<Kernel>())
        checkMultiplyAdd(kernel);
};

auto tKernelMagnitudes = test("Spectrum/everyRunnableKernelGetsMagnitudes") = []
{
    for (const auto& kernel: esimd::runnableKernels<Kernel>())
        checkMagnitudes(kernel);
};

template <typename Operations>
void checkChoice(const Operations& (*choose)(int) noexcept,
                 Operations Kernel::* operations)
{
    for (auto size = 1; size <= largestExhaustiveSize; size *= 2)
    {
        auto baseline = (esimd::baselineKernel<Kernel>().*operations).minSize;
        auto widestFit = 0;

        for (const auto& kernel: esimd::runnableKernels<Kernel>())
            if ((kernel.*operations).minSize <= size)
                widestFit = std::max(widestFit, (kernel.*operations).minSize);

        check(choose(size).minSize == (widestFit > 0 ? widestFit : baseline));
    }
}

auto tKernelChoice = test("FFT/widestKernelThatFitsIsChosen") = []
{
    checkChoice(MakeASound::DSP::Detail::chooseComplexFFTKernel,
                &Kernel::complexTransform);
    checkChoice(MakeASound::DSP::Detail::chooseRealFFTKernel, &Kernel::realPasses);
    checkChoice(MakeASound::DSP::Detail::chooseSpectrumKernel, &Kernel::spectrum);
};

auto tAnyCountMismatch =
    test("Spectrum/mismatchedBinCountsAreRejectedAtAnyBinCount") = []
{
    for (auto numBins = 1; numBins <= largestTestedBinCount; ++numBins)
    {
        auto a = makeNoiseSpectrum(numBins, 60);
        auto b = makeNoiseSpectrum(numBins + 1, 70);
        auto sum = Spectrum {numBins};
        auto magnitudes = makeSignal(numBins + 1, marker);
        fill(sum, marker);

        multiplyAdd(a, b, sum);
        multiplyAdd(b, a, sum);
        check(holdsOnly(sum, marker));

        getMagnitudes(a, magnitudes);
        check(holdsOnly(magnitudes, 0.f));
    }
};

auto tMagnitudesMismatch = test("Spectrum/mismatchedMagnitudesAreSilent") = []
{
    auto spectrum = Spectrum {4};
    fill(spectrum, 1.f);

    for (auto size: {0, 3, 5})
    {
        auto magnitudes = makeSignal(size, marker);
        getMagnitudes(spectrum, magnitudes);
        check(holdsOnly(magnitudes, 0.f));
    }
};

auto tSpectrumEmpty = test("Spectrum/emptySpectrumHasNoBins") = []
{
    for (auto numBins: {-1, 0})
        check(Spectrum {numBins}.getNumBins() == 0);

    auto spectrum = Spectrum {};
    spectrum.clear();

    check(spectrum.getNumBins() == 0);
    check(spectrum.getReal().empty());
    check(spectrum.getImaginary().empty());
    check(std::as_const(spectrum).getReal().empty());
    check(std::as_const(spectrum).getImaginary().empty());
};

auto tSpectrumClear = test("Spectrum/startsAndClearsToZero") = []
{
    auto spectrum = Spectrum {9};

    check(spectrum.getNumBins() == 9);
    check(spectrum.getReal().size() == 9);
    check(spectrum.getImaginary().size() == 9);
    check(holdsOnly(spectrum, 0.f));

    fill(spectrum, marker);
    check(holdsOnly(spectrum, marker));

    spectrum.clear();
    check(holdsOnly(spectrum, 0.f));
    check(spectrum.getNumBins() == 9);
};

auto tSpectrumMove = test("Spectrum/movingCarriesTheBins") = []
{
    static_assert(!std::is_copy_constructible_v<Spectrum>);
    static_assert(std::is_nothrow_move_constructible_v<Spectrum>);
    static_assert(std::is_nothrow_move_assignable_v<Spectrum>);

    auto source = Spectrum {3};
    setBin(source, 2, 1.f, 2.f);

    auto moved = std::move(source);
    check(getBin(moved, 2) == Complex {1.0, 2.0});
    check(source.getNumBins() == 0);
    check(source.getReal().empty());

    source = std::move(moved);
    check(getBin(source, 2) == Complex {1.0, 2.0});
    check(moved.getNumBins() == 0);
};
} // namespace
} // namespace FFTTests
