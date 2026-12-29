#include <MakeASound/GPU/MakeASoundGPU.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <vector>

namespace GPUFFTTests
{
using namespace nano;
using namespace eacp::GPU;

using MakeASound::Channel;
using MakeASound::ConstChannel;
using MakeASound::GPUFFT;

namespace DSP = MakeASound::DSP;

namespace
{
using Signal = std::vector<float>;

constexpr auto smallestSize = 1 << 5;
constexpr auto largestCommonSize = 1 << 16;
constexpr auto largestSize = 1 << 20;
constexpr auto maxRelativeError = 1.0e-4;

const auto unsupportedSizes =
    std::vector<int> {-32, 0, 1, 16, 33, 48, 1000, 2 * largestSize};

bool canRunOnGPU()
{
    auto& device = Device::shared();
    return device.isValid() && device.supportsReadback();
}

Signal makeSignal(int size)
{
    return Signal(static_cast<std::size_t>(size));
}

Signal makeNoise(int size)
{
    auto generator = std::mt19937 {1234u};
    auto signal = makeSignal(size);

    for (auto& sample: signal)
        sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return signal;
}

Signal makeImpulse(int size, int position)
{
    auto signal = makeSignal(size);
    signal[static_cast<std::size_t>(position)] = 1.f;
    return signal;
}

Signal makeSine(int size, double cycles)
{
    auto signal = makeSignal(size);

    for (auto i = 0; i < size; ++i)
        signal[static_cast<std::size_t>(i)] =
            static_cast<float>(std::sin(2.0 * std::numbers::pi * cycles * i / size));

    return signal;
}

Buffer upload(const Signal& signal)
{
    return Device::shared().makeBuffer(std::span<const float> {signal},
                                       BufferUsage::Storage);
}

Signal readBack(const Buffer& buffer, int size)
{
    auto values = Signal(static_cast<std::size_t>(size),
                         std::numeric_limits<float>::quiet_NaN());
    buffer.read(values.data(),
                static_cast<std::int64_t>(values.size() * sizeof(float)));
    return values;
}

struct Bins
{
    Signal real;
    Signal imaginary;
    Signal magnitudes;
};

Bins readBins(const GPUFFT& fft)
{
    auto numBins = fft.getNumBins();
    return {readBack(fft.getReal(), numBins),
            readBack(fft.getImaginary(), numBins),
            readBack(fft.getMagnitudes(), numBins)};
}

Bins transformOnGPU(const Signal& signal,
                    DispatchOrder order = DispatchOrder::Serial)
{
    auto fft = GPUFFT {static_cast<int>(signal.size())};
    check(fft.isValid());

    auto input = upload(signal);
    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute({}, order);
        fft.encode(pass, input);
    }

    commands.commit();
    return readBins(fft);
}

Signal toSignal(ConstChannel channel)
{
    return Signal(channel.begin(), channel.end());
}

Bins transformOnCPU(const Signal& signal)
{
    auto size = static_cast<int>(signal.size());
    auto fft = DSP::FFT {size};
    auto spectrum = fft.makeSpectrum();
    auto magnitudes = makeSignal(fft.getNumBins());

    fft.forward(ConstChannel {signal.data(), size}, spectrum);
    DSP::getMagnitudes(spectrum, Channel {magnitudes.data(), fft.getNumBins()});

    return {
        toSignal(spectrum.getReal()), toSignal(spectrum.getImaginary()), magnitudes};
}

double largestDifference(const Signal& actual, const Signal& expected)
{
    if (actual.size() != expected.size())
        return std::numeric_limits<double>::infinity();

    auto largest = 0.0;

    for (auto i = std::size_t {0}; i < actual.size(); ++i)
    {
        if (!std::isfinite(actual[i]))
            return std::numeric_limits<double>::infinity();

        largest = std::max(largest,
                           std::abs(static_cast<double>(actual[i]) - expected[i]));
    }

    return largest;
}

double getRelativeError(const Bins& actual, const Bins& expected)
{
    auto error =
        std::max({largestDifference(actual.real, expected.real),
                  largestDifference(actual.imaginary, expected.imaginary),
                  largestDifference(actual.magnitudes, expected.magnitudes)});

    return error / std::ranges::max(expected.magnitudes);
}

void checkMatchesCPU(const Bins& actual, const Signal& signal, const char* name)
{
    auto error = getRelativeError(actual, transformOnCPU(signal));

    check(error < maxRelativeError,
          std::string {name} + " of " + std::to_string(signal.size())
              + ": relative error " + std::to_string(error * 1.0e6) + "e-6");
    check(actual.imaginary.front() == 0.f);
    check(actual.imaginary.back() == 0.f);
}

void checkMatchesCPU(const Signal& signal, const char* name)
{
    checkMatchesCPU(transformOnGPU(signal), signal, name);
}

template <typename Function>
void forEachCommonSize(const Function& function)
{
    for (auto size = smallestSize; size <= largestCommonSize; size *= 2)
        function(size);
}

auto tNoise = test("GPUFFT/matchesTheCPUOnNoise") = []
{
    if (!canRunOnGPU())
        return;

    forEachCommonSize([](int size) { checkMatchesCPU(makeNoise(size), "noise"); });
    checkMatchesCPU(makeNoise(largestSize), "noise");
};

auto tImpulse = test("GPUFFT/matchesTheCPUOnAnImpulse") = []
{
    if (!canRunOnGPU())
        return;

    forEachCommonSize(
        [](int size)
        {
            checkMatchesCPU(makeImpulse(size, 0), "first-sample impulse");
            checkMatchesCPU(makeImpulse(size, size / 2 + 3), "later impulse");
        });
};

auto tSine = test("GPUFFT/matchesTheCPUOnASine") = []
{
    if (!canRunOnGPU())
        return;

    forEachCommonSize(
        [](int size)
        {
            checkMatchesCPU(makeSine(size, 5.0), "sine on a bin");
            checkMatchesCPU(makeSine(size, size / 7.3), "sine between bins");
        });
};

auto tConcurrent = test("GPUFFT/ordersItsStagesInAConcurrentPass") = []
{
    if (!canRunOnGPU())
        return;

    auto signal = makeNoise(largestCommonSize);
    checkMatchesCPU(
        transformOnGPU(signal, DispatchOrder::Concurrent), signal, "noise");
};

auto tReuse = test("GPUFFT/transformsAgainInTheSamePass") = []
{
    if (!canRunOnGPU())
        return;

    constexpr auto size = 2048;
    auto noise = makeNoise(size);
    auto sine = makeSine(size, 12.5);
    auto first = upload(noise);
    auto second = upload(sine);
    auto fft = GPUFFT {size};
    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        fft.encode(pass, first);
        fft.encode(pass, second);
    }

    commands.commit();
    checkMatchesCPU(readBins(fft), sine, "second transform");
};

struct SquareKernel final : ComputeProgram
{
    SquareKernel() { compile(); }

    void define() override
    {
        auto bin = threadId();
        auto value = magnitudes[bin];
        write(squares, bin, value * value);
    }

    Uniform<InputBuffer> magnitudes;
    Uniform<OutputBuffer> squares;

    EACP_SHADER(magnitudes, squares)
};

auto tLaterKernel = test("GPUFFT/feedsAKernelInTheSamePass") = []
{
    if (!canRunOnGPU())
        return;

    constexpr auto size = 1024;
    auto signal = makeNoise(size);
    auto input = upload(signal);
    auto fft = GPUFFT {size};
    auto numBins = fft.getNumBins();
    auto squares = Device::shared().makeBuffer(
        static_cast<std::int64_t>(numBins * sizeof(float)));

    auto kernel = SquareKernel {};
    kernel.magnitudes = fft.getMagnitudes();
    kernel.squares = squares;
    kernel.prepare();

    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        fft.encode(pass, input);
        pass.dispatch(kernel, numBins);
    }

    commands.commit();

    auto expected = transformOnCPU(signal).magnitudes;

    for (auto& value: expected)
        value *= value;

    auto error = largestDifference(readBack(squares, numBins), expected);
    check(error < maxRelativeError * std::ranges::max(expected));
};

struct QuadCorner
{
    float position[2];
};

constexpr QuadCorner quadCorners[] = {{{-1.f, -1.f}},
                                      {{1.f, -1.f}},
                                      {{-1.f, 1.f}},
                                      {{-1.f, 1.f}},
                                      {{1.f, -1.f}},
                                      {{1.f, 1.f}}};

struct MagnitudeBars final : ShaderProgram
{
    MagnitudeBars() { compile(); }

    void define() override
    {
        auto position = vertexInput(&QuadCorner::position);
        auto across = varying(position).x() * 0.5f + 0.5f;

        setPosition(float4(position, 0.f, 1.f));

        auto level = magnitudes[toUInt(across * numBins)] * scale;
        setFragment(float4(level, level, level, 1.f));
    }

    Uniform<InputBuffer> magnitudes;
    Uniform<Float> numBins;
    Uniform<Float> scale;

    EACP_SHADER(magnitudes, numBins, scale)
};

// One pixel across for each bin, its brightness the bin's magnitude.
struct MagnitudesView final : GPUView
{
    explicit MagnitudesView(const Signal& signal)
        : fft(static_cast<int>(signal.size()))
        , input(upload(signal))
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, static_cast<float>(fft.getNumBins()), 2.f});

        bars.setVertices(quadCorners);
        bars.magnitudes = fft.getMagnitudes();
        bars.numBins = static_cast<float>(fft.getNumBins());
        bars.scale = 2.f / static_cast<float>(fft.getSize());
        bars.prepare(sampleCount());
    }

    void render(Frame& frame) override
    {
        {
            auto pass = frame.beginCompute();
            fft.encode(pass, input);
        }

        auto pass = frame.beginPass({eacp::Graphics::Color {1.f, 0.f, 0.f}});
        pass.draw(bars);
    }

    GPUFFT fft;
    Buffer input;
    MagnitudeBars bars;
};

auto tRender = test("GPUFFT/feedsARenderPassInTheSameFrame") = []
{
    if (!canRunOnGPU())
        return;

    constexpr auto size = 64;
    constexpr auto toneBin = 11;

    auto view = MagnitudesView {makeSine(size, toneBin)};
    auto image = view.renderToImage(1.f);

    check(image.width() == view.fft.getNumBins());

    for (auto bin = 0; bin < image.width(); ++bin)
    {
        auto pixel = image.at(bin, 0);
        auto expected = bin == toneBin ? 1.f : 0.f;
        check(std::abs(pixel.r - expected) < 0.01f);
        check(std::abs(pixel.g - expected) < 0.01f);
    }
};

auto tUnsupported = test("GPUFFT/isInvalidWithAnUnsupportedSize") = []
{
    for (auto size: unsupportedSizes)
        check(!GPUFFT::isSupportedSize(size));

    for (auto size = smallestSize; size <= largestSize; size *= 2)
        check(GPUFFT::isSupportedSize(size));

    if (!canRunOnGPU())
        return;

    for (auto size: unsupportedSizes)
    {
        auto fft = GPUFFT {size};
        check(!fft.isValid());
        check(fft.getSize() == 0);
        check(fft.getNumBins() == 0);
        check(!fft.getMagnitudes().isValid());

        auto input = upload(makeNoise(smallestSize));
        auto commands = Device::shared().makeCommandBuffer();
        auto pass = commands.beginCompute();
        fft.encode(pass, input);
        check(pass.recorded().dispatches == 0);
    }
};

auto tShortSignal = test("GPUFFT/recordsNothingForAShortSignal") = []
{
    if (!canRunOnGPU())
        return;

    auto fft = GPUFFT {2 * smallestSize};
    auto input = upload(makeNoise(smallestSize));
    auto commands = Device::shared().makeCommandBuffer();
    auto pass = commands.beginCompute();

    fft.encode(pass, input);
    check(pass.recorded().dispatches == 0);
};
} // namespace
} // namespace GPUFFTTests
