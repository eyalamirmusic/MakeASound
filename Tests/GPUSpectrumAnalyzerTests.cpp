#include <MakeASound/GPU/MakeASoundGPU.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <string>
#include <vector>

namespace GPUSpectrumAnalyzerTests
{
using namespace nano;
using namespace eacp::GPU;

using MakeASound::GPUSpectrumAnalyzer;
using MakeASound::GPUSpectrumOptions;

namespace
{
using Values = std::vector<float>;

constexpr auto sampleRate = 48000.0;
constexpr auto frameSeconds = 0.016;

bool canRunOnGPU()
{
    auto& device = Device::shared();
    return device.isValid() && device.supportsReadback();
}

Values makeSine(double frequency, int size)
{
    auto signal = Values(static_cast<std::size_t>(size));

    for (auto i = 0; i < size; ++i)
        signal[static_cast<std::size_t>(i)] = static_cast<float>(
            std::sin(2.0 * std::numbers::pi * frequency * i / sampleRate));

    return signal;
}

Values makeNoise(int size)
{
    auto generator = std::mt19937 {1234u};
    auto signal = Values(static_cast<std::size_t>(size));

    for (auto& sample: signal)
        sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return signal;
}

Values makeSilence(int size)
{
    return Values(static_cast<std::size_t>(size));
}

double getBinFrequency(int bin, int fftSize)
{
    return bin * sampleRate / fftSize;
}

int getBandOf(double frequency, const GPUSpectrumOptions& options)
{
    auto octaves = std::log(options.maxFrequency / options.minFrequency);
    return static_cast<int>(std::log(frequency / options.minFrequency) / octaves
                            * options.numBands);
}

void add(GPUSpectrumAnalyzer& analyzer, const Values& signal)
{
    analyzer.addSamples({signal.data(), static_cast<int>(signal.size())},
                        sampleRate);
}

void run(GPUSpectrumAnalyzer& analyzer,
         double deltaSeconds,
         DispatchOrder order = DispatchOrder::Serial)
{
    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute({}, order);
        analyzer.encode(pass, deltaSeconds);
    }

    commands.commit();
}

void run(GPUSpectrumAnalyzer& analyzer, const Values& signal, double deltaSeconds)
{
    add(analyzer, signal);
    run(analyzer, deltaSeconds);
}

Values readBack(const Buffer& buffer, int size)
{
    auto values = Values(static_cast<std::size_t>(size),
                         std::numeric_limits<float>::quiet_NaN());
    buffer.read(values.data(),
                static_cast<std::int64_t>(values.size() * sizeof(float)));
    return values;
}

Values readLevels(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getLevels(), analyzer.getOptions().numBands);
}

Values readPeaks(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getPeaks(), analyzer.getOptions().numBands);
}

Values readEnergies(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getEnergies(), GPUSpectrumAnalyzer::numEnergies);
}

Values readWaveform(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getWaveform(), analyzer.getOptions().fftSize);
}

Values readHistoryRow(const GPUSpectrumAnalyzer& analyzer, int row)
{
    auto& options = analyzer.getOptions();
    auto history =
        readBack(analyzer.getHistory(), options.numBands * options.numHistoryRows);
    auto first = history.begin() + row * options.numBands;
    return Values(first, first + options.numBands);
}

int getLoudestBand(const Values& levels)
{
    return static_cast<int>(std::ranges::max_element(levels) - levels.begin());
}

bool isSilent(const Values& values)
{
    return std::ranges::all_of(values, [](float value) { return value == 0.f; });
}

bool areLevels(const Values& values)
{
    return std::ranges::all_of(
        values, [](float value) { return value >= 0.f && value <= 1.f; });
}

bool areClose(const Values& a, const Values& b, float tolerance)
{
    return std::ranges::equal(a,
                              b,
                              [tolerance](float x, float y)
                              { return std::abs(x - y) <= tolerance; });
}

GPUSpectrumOptions makeInstantOptions()
{
    auto options = GPUSpectrumOptions {};
    options.attackSeconds = 0.0;
    options.releaseSeconds = 0.0;
    options.historyRowSeconds = 0.0;
    return options;
}

float toLevel(double decibels, const GPUSpectrumOptions& options)
{
    return static_cast<float>((decibels - options.minDecibels)
                              / (options.maxDecibels - options.minDecibels));
}

auto tBeforeEncoding = test("GPUSpectrumAnalyzer/isSilentBeforeTheFirstEncode") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {};
    check(analyzer.isValid());
    add(analyzer, makeNoise(4096));

    check(isSilent(readLevels(analyzer)));
    check(isSilent(readPeaks(analyzer)));
    check(isSilent(readEnergies(analyzer)));
    check(isSilent(readWaveform(analyzer)));

    for (auto row = 0; row < analyzer.getOptions().numHistoryRows; row += 31)
        check(isSilent(readHistoryRow(analyzer, row)));
};

auto tSine =
    test("GPUSpectrumAnalyzer/putsAFullScaleSineInItsBandAtZeroDecibels") = []
{
    if (!canRunOnGPU())
        return;

    auto options = makeInstantOptions();
    options.minDecibels = -100.0;
    options.maxDecibels = 10.0;

    for (auto bin: {4, 9, 100, 555, 1500})
    {
        auto analyzer = GPUSpectrumAnalyzer {options};
        auto frequency = getBinFrequency(bin, options.fftSize);
        run(analyzer, makeSine(frequency, options.fftSize), frameSeconds);

        auto levels = readLevels(analyzer);
        auto band = getBandOf(frequency, options);
        auto level = levels[static_cast<std::size_t>(band)];

        check(getLoudestBand(levels) == band, "bin " + std::to_string(bin));
        check(std::abs(level - toLevel(0.0, options)) < 0.001f,
              "bin " + std::to_string(bin) + ": " + std::to_string(level));
    }
};

auto tSineBetweenBins =
    test("GPUSpectrumAnalyzer/readsASineBetweenBinsWithinTheWindowsLoss") = []
{
    if (!canRunOnGPU())
        return;

    constexpr auto worstHannLoss = 1.43;
    auto options = makeInstantOptions();
    options.maxDecibels = 10.0;

    auto analyzer = GPUSpectrumAnalyzer {options};
    auto frequency = 200.5 * sampleRate / options.fftSize;
    run(analyzer, makeSine(frequency, options.fftSize), frameSeconds);

    auto loudest = std::ranges::max(readLevels(analyzer));
    check(loudest > toLevel(-worstHannLoss, options));
    check(loudest < toLevel(0.1, options));
};

auto tBandFrequency =
    test("GPUSpectrumAnalyzer/spacesItsBandsEvenlyInLogFrequency") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {};
    auto& options = analyzer.getOptions();

    for (auto band = 0; band < options.numBands; ++band)
        check(getBandOf(analyzer.getBandFrequency(band), options) == band);
};

auto tSilence = test("GPUSpectrumAnalyzer/isSilentOnSilence") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {};
    run(analyzer, frameSeconds);
    run(analyzer, makeSilence(4096), frameSeconds);

    check(isSilent(readLevels(analyzer)));
    check(isSilent(readPeaks(analyzer)));
    check(isSilent(readEnergies(analyzer)));
    check(isSilent(readHistoryRow(analyzer, analyzer.getNewestHistoryRow())));
};

auto tFrameRate = test("GPUSpectrumAnalyzer/smoothsTheSameAtAnyFrameRate") = []
{
    if (!canRunOnGPU())
        return;

    auto options = GPUSpectrumOptions {};
    options.attackSeconds = 0.03;
    options.releaseSeconds = 0.1;

    auto slow = GPUSpectrumAnalyzer {options};
    auto fast = GPUSpectrumAnalyzer {options};

    for (auto& signal: {makeNoise(options.fftSize), makeSilence(options.fftSize)})
    {
        run(slow, signal, 2.0 * frameSeconds);
        run(fast, signal, frameSeconds);
        run(fast, frameSeconds);

        check(!isSilent(readLevels(slow)));
        check(areClose(readLevels(slow), readLevels(fast), 1.0e-4f));
        check(areClose(readPeaks(slow), readPeaks(fast), 1.0e-4f));
    }
};

auto tPeaks = test("GPUSpectrumAnalyzer/dropsItsPeaksSlowerThanItsLevels") = []
{
    if (!canRunOnGPU())
        return;

    auto options = GPUSpectrumOptions {};
    options.attackSeconds = 0.0;

    auto analyzer = GPUSpectrumAnalyzer {options};
    auto frequency = getBinFrequency(100, options.fftSize);
    auto band = static_cast<std::size_t>(getBandOf(frequency, options));

    run(analyzer, makeSine(frequency, options.fftSize), frameSeconds);
    auto start = readLevels(analyzer)[band];
    check(readPeaks(analyzer)[band] == start);

    run(analyzer, makeSilence(options.fftSize), 0.1);
    auto level = readLevels(analyzer)[band];
    auto peak = readPeaks(analyzer)[band];
    auto expectedFall = 0.1 * options.peakFallDecibelsPerSecond
                        / (options.maxDecibels - options.minDecibels);

    check(level < peak);
    check(std::abs(start - peak - expectedFall) < 1.0e-4);

    for (auto i = 0; i < 100; ++i)
        run(analyzer, 0.1);

    check(readLevels(analyzer)[band] < 1.0e-6f);
    check(readPeaks(analyzer)[band] < 1.0e-6f);
};

auto tHistory = test("GPUSpectrumAnalyzer/keepsOlderRowsInItsHistory") = []
{
    if (!canRunOnGPU())
        return;

    auto options = makeInstantOptions();
    options.numHistoryRows = 4;

    auto analyzer = GPUSpectrumAnalyzer {options};
    auto expected = std::vector<Values> {};

    for (auto bin: {20, 50, 100, 200, 400, 800})
    {
        auto frequency = getBinFrequency(bin, options.fftSize);
        run(analyzer, makeSine(frequency, options.fftSize), frameSeconds);
        expected.push_back(readLevels(analyzer));
        check(!isSilent(expected.back()));
    }

    for (auto age = 0; age < options.numHistoryRows; ++age)
    {
        auto row = (analyzer.getNewestHistoryRow() + options.numHistoryRows - age)
                   % options.numHistoryRows;
        auto& levels = expected[expected.size() - 1 - static_cast<std::size_t>(age)];
        check(readHistoryRow(analyzer, row) == levels);
    }
};

auto tTimedHistory = test("GPUSpectrumAnalyzer/startsHistoryRowsOnTime") = []
{
    if (!canRunOnGPU())
        return;

    auto options = makeInstantOptions();
    options.numHistoryRows = 8;
    options.historyRowSeconds = 0.01;

    auto analyzer = GPUSpectrumAnalyzer {options};
    auto firstRow = analyzer.getNewestHistoryRow();

    run(analyzer, makeNoise(options.fftSize), 0.004);
    check(analyzer.getNewestHistoryRow() == firstRow);
    check(std::abs(analyzer.getHistoryRowProgress() - 0.4) < 1.0e-9);

    auto noiseLevels = readLevels(analyzer);
    check(readHistoryRow(analyzer, firstRow) == noiseLevels);

    run(analyzer,
        makeSine(getBinFrequency(100, options.fftSize), options.fftSize),
        0.028);
    check(analyzer.getNewestHistoryRow() == firstRow + 3);
    check(std::abs(analyzer.getHistoryRowProgress() - 0.2) < 1.0e-9);

    auto sineLevels = readLevels(analyzer);
    check(readHistoryRow(analyzer, firstRow) == noiseLevels);

    for (auto row = firstRow + 1; row <= firstRow + 3; ++row)
        check(readHistoryRow(analyzer, row) == sineLevels);

    run(analyzer, 1000.0);

    for (auto row = 0; row < options.numHistoryRows; ++row)
        check(readHistoryRow(analyzer, row) == sineLevels);
};

auto tWaveform = test("GPUSpectrumAnalyzer/keepsTheLatestSamplesInOrder") = []
{
    if (!canRunOnGPU())
        return;

    auto options = GPUSpectrumOptions {};
    options.fftSize = 64;

    auto analyzer = GPUSpectrumAnalyzer {options};
    auto signal = makeNoise(200);
    auto numAdded = 0;

    for (auto blockSize: {10, 60, 7, 100, 23})
    {
        analyzer.addSamples({signal.data() + numAdded, blockSize}, sampleRate);
        numAdded += blockSize;
        run(analyzer, frameSeconds);

        auto expected = makeSilence(options.fftSize);
        auto numKept = std::min(numAdded, options.fftSize);
        std::copy_n(
            signal.begin() + numAdded - numKept, numKept, expected.end() - numKept);
        check(readWaveform(analyzer) == expected);
    }
};

auto tSampleRate = test("GPUSpectrumAnalyzer/dropsItsWindowWithTheSampleRate") = []
{
    if (!canRunOnGPU())
        return;

    auto options = makeInstantOptions();
    auto analyzer = GPUSpectrumAnalyzer {options};
    auto noise = makeNoise(options.fftSize);
    run(analyzer, noise, frameSeconds);

    analyzer.addSamples({}, 8000.0);
    run(analyzer, frameSeconds);
    check(isSilent(readWaveform(analyzer)));

    analyzer.addSamples({noise.data(), options.fftSize}, 8000.0);
    run(analyzer, frameSeconds);

    auto levels = readLevels(analyzer);
    auto firstAboveNyquist = getBandOf(4000.0, options) + 1;
    check(levels.front() > 0.f);
    check(isSilent(Values(levels.begin() + firstAboveNyquist, levels.end())));
};

auto tEnergies = test("GPUSpectrumAnalyzer/averagesItsEnergiesOverTheirBands") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    run(analyzer, makeNoise(4096), frameSeconds);

    auto levels = readLevels(analyzer);

    auto getMean = [&](double from, double to)
    {
        auto sum = 0.0;
        auto count = 0;

        for (auto band = 0; band < static_cast<int>(levels.size()); ++band)
        {
            auto frequency = analyzer.getBandFrequency(band);

            if (frequency >= from && frequency < to)
            {
                sum += levels[static_cast<std::size_t>(band)];
                ++count;
            }
        }

        return static_cast<float>(sum / count);
    };

    auto expected = Values {getMean(0.0, 250.0),
                            getMean(250.0, 4000.0),
                            getMean(4000.0, 30000.0),
                            getMean(0.0, 30000.0)};
    check(areClose(readEnergies(analyzer), expected, 1.0e-4f));
};

auto tExtremes = test("GPUSpectrumAnalyzer/staysInRangeAtItsSmallestAndLargest") = []
{
    if (!canRunOnGPU())
        return;

    for (auto fftSize: {32, 65536})
    {
        for (auto numBands: {1, 2, 4096})
        {
            auto options = GPUSpectrumOptions {};
            options.fftSize = fftSize;
            options.numBands = numBands;
            options.numHistoryRows = numBands == 4096 ? 1 : 4096;

            auto analyzer = GPUSpectrumAnalyzer {options};
            check(analyzer.isValid());

            for (auto i = 0; i < 3; ++i)
                run(analyzer, makeNoise(fftSize), frameSeconds);

            check(!isSilent(readLevels(analyzer)));
            check(areLevels(readLevels(analyzer)));
            check(areLevels(readPeaks(analyzer)));
            check(areLevels(readEnergies(analyzer)));
            check(
                areLevels(readHistoryRow(analyzer, analyzer.getNewestHistoryRow())));
        }
    }
};

auto tBadSamples = test("GPUSpectrumAnalyzer/recoversFromInvalidSamples") = []
{
    if (!canRunOnGPU())
        return;

    auto options = makeInstantOptions();
    auto analyzer = GPUSpectrumAnalyzer {options};
    auto signal = makeNoise(options.fftSize);
    signal[10] = std::numeric_limits<float>::quiet_NaN();
    signal[20] = std::numeric_limits<float>::infinity();
    signal[30] = std::numeric_limits<float>::max();

    run(analyzer, signal, frameSeconds);
    run(analyzer, std::numeric_limits<double>::quiet_NaN());
    check(areLevels(readLevels(analyzer)));
    check(areLevels(readPeaks(analyzer)));

    run(analyzer, makeSilence(options.fftSize), frameSeconds);
    check(isSilent(readLevels(analyzer)));
};

auto tConcurrent = test("GPUSpectrumAnalyzer/ordersItsStagesInAConcurrentPass") = []
{
    if (!canRunOnGPU())
        return;

    auto serial = GPUSpectrumAnalyzer {};
    auto concurrent = GPUSpectrumAnalyzer {};

    for (auto& signal: {makeNoise(4096), makeSine(440.0, 1000)})
    {
        add(serial, signal);
        add(concurrent, signal);
        run(serial, frameSeconds);
        run(concurrent, frameSeconds, DispatchOrder::Concurrent);
    }

    check(areClose(readLevels(serial), readLevels(concurrent), 1.0e-5f));
    check(areClose(readEnergies(serial), readEnergies(concurrent), 1.0e-5f));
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

struct LevelBars final : ShaderProgram
{
    LevelBars() { compile(); }

    void define() override
    {
        auto position = vertexInput(&QuadCorner::position);
        auto across = varying(position).x() * 0.5f + 0.5f;

        setPosition(float4(position, 0.f, 1.f));

        auto band = toUInt(across * numBands);
        auto level = levels[band];
        auto newest = history[firstElement + band];
        setFragment(float4(level, newest, 0.f, 1.f));
    }

    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> history;
    Uniform<Float> numBands;
    Uniform<UInt> firstElement;

    EACP_SHADER(levels, history, numBands, firstElement)
};

// One pixel across for each band: red its level, green its newest history row.
struct LevelsView final : GPUView
{
    explicit LevelsView(const GPUSpectrumOptions& options)
        : analyzer(options)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, static_cast<float>(options.numBands), 2.f});

        bars.setVertices(quadCorners);
        bars.levels = analyzer.getLevels();
        bars.history = analyzer.getHistory();
        bars.numBands = static_cast<float>(options.numBands);
        bars.prepare(sampleCount());
    }

    void render(Frame& frame) override
    {
        {
            auto pass = frame.beginCompute();
            analyzer.encode(pass, frameSeconds);
        }

        bars.firstElement = static_cast<unsigned>(analyzer.getNewestHistoryRow()
                                                  * analyzer.getOptions().numBands);

        auto pass = frame.beginPass({eacp::Graphics::Color {0.f, 0.f, 1.f}});
        pass.draw(bars);
    }

    GPUSpectrumAnalyzer analyzer;
    LevelBars bars;
};

auto tRender = test("GPUSpectrumAnalyzer/feedsARenderPassInEveryFrame") = []
{
    if (!canRunOnGPU())
        return;

    auto options = makeInstantOptions();
    options.numBands = 64;
    options.numHistoryRows = 3;

    auto view = LevelsView {options};

    for (auto bin: {30, 60, 120, 240, 480, 960, 60, 30})
    {
        auto frequency = getBinFrequency(bin, options.fftSize);
        add(view.analyzer, makeSine(frequency, options.fftSize));

        auto image = view.renderToImage(1.f);
        auto levels = readLevels(view.analyzer);

        check(image.width() == options.numBands);
        check(getLoudestBand(levels) == getBandOf(frequency, options));

        for (auto band = 0; band < image.width(); ++band)
        {
            auto pixel = image.at(band, 0);
            auto level = levels[static_cast<std::size_t>(band)];
            check(std::abs(pixel.r - level) < 0.01f);
            check(std::abs(pixel.g - level) < 0.01f);
        }
    }
};

auto tInvalid = test("GPUSpectrumAnalyzer/isInvalidWithBadOptions") = []
{
    auto checkInvalid = [](const auto& change)
    {
        auto options = GPUSpectrumOptions {};
        check(options.isValid());
        change(options);
        check(!options.isValid());

        if (!canRunOnGPU())
            return;

        auto analyzer = GPUSpectrumAnalyzer {options};
        auto noise = makeNoise(64);
        check(!analyzer.isValid());
        check(!analyzer.getLevels().isValid());
        check(!analyzer.getHistory().isValid());

        analyzer.addSamples({noise.data(), 64}, sampleRate);

        auto commands = Device::shared().makeCommandBuffer();
        auto pass = commands.beginCompute();
        analyzer.encode(pass, frameSeconds);
        check(pass.recorded().dispatches == 0);
    };

    using Options = GPUSpectrumOptions;
    checkInvalid([](Options& options) { options.fftSize = 1000; });
    checkInvalid([](Options& options) { options.numBands = 0; });
    checkInvalid([](Options& options) { options.numBands = 4097; });
    checkInvalid([](Options& options) { options.numHistoryRows = 0; });
    checkInvalid([](Options& options) { options.minFrequency = 0.0; });
    checkInvalid([](Options& options) { options.maxFrequency = 20.0; });
    checkInvalid([](Options& options) { options.minDecibels = 0.0; });
    checkInvalid([](Options& options) { options.minDecibels = -201.0; });
    checkInvalid([](Options& options) { options.releaseSeconds = -1.0; });
    checkInvalid([](Options& options) { options.attackSeconds = std::nan(""); });
};
} // namespace
} // namespace GPUSpectrumAnalyzerTests
