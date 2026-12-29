#include "GPUSpectrumAnalyzer.h"

#include "GPUBuffers.h"
#include "GPUFFT.h"
#include "GPUSpectrumKernels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace MakeASound
{
namespace
{
constexpr auto maxSpectrumCount = 4096;
constexpr auto lowestSpectrumDecibels = -200.0;
constexpr auto spectrumMidFrequency = 250.0;
constexpr auto spectrumTrebleFrequency = 4000.0;
constexpr auto numSpectrumUploads = eacp::GPU::StreamingBuffers::framesInFlight + 1;
constexpr auto maxSpectrumSample = 1.0e6f;

bool isSpectrumCount(int count) noexcept
{
    return count >= 1 && count <= maxSpectrumCount;
}

bool isSpectrumRange(double low, double high) noexcept
{
    return std::isfinite(low) && std::isfinite(high) && low < high;
}

bool isSpectrumRate(double value) noexcept
{
    return std::isfinite(value) && value >= 0.0;
}

float getFiniteSample(float sample) noexcept
{
    return std::isfinite(sample)
               ? std::clamp(sample, -maxSpectrumSample, maxSpectrumSample)
               : 0.f;
}

float getKeptProportion(double deltaSeconds, double timeConstant) noexcept
{
    return timeConstant > 0.0
               ? static_cast<float>(std::exp(-deltaSeconds / timeConstant))
               : 0.f;
}

eacp::GPU::Buffer makeSilentBuffer(eacp::GPU::Device& device, int numFloats)
{
    return Detail::makeFloatBuffer(
        device, std::vector<float>(static_cast<std::size_t>(numFloats)));
}

struct SpectrumUpload
{
    explicit SpectrumUpload(eacp::GPU::Device& device, int numSamples)
        : samples(device.makeBuffer(Detail::getFloatBytes(numSamples)))
    {
    }

    void write(ConstChannel source, int offset, bool isFree)
    {
        if (source.empty())
            return;

        auto bytes = Detail::getFloatBytes(source.size());
        auto byteOffset = Detail::getFloatBytes(offset);

        if (isFree)
            samples.updateUnordered(source.data(), bytes, byteOffset);
        else
            samples.update(source.data(), bytes, byteOffset);
    }

    eacp::GPU::Buffer samples;
    std::uint64_t firstFreeFrame = 0;
};

class SpectrumHistoryClock
{
public:
    // Returns how many rows start.
    int advance(double deltaSeconds, double rowSeconds, int numRows) noexcept
    {
        auto numStarted = 1;

        if (rowSeconds > 0.0)
        {
            auto elapsed = secondsIntoRow + deltaSeconds;
            auto rowsElapsed = std::floor(elapsed / rowSeconds);

            secondsIntoRow = std::max(0.0, elapsed - rowsElapsed * rowSeconds);
            numStarted = static_cast<int>(
                std::min(rowsElapsed, static_cast<double>(numRows)));
        }

        newestRow = (newestRow + numStarted) % numRows;
        return numStarted;
    }

    int getNewestRow() const noexcept { return newestRow; }

    double getProgress(double rowSeconds) const noexcept
    {
        return rowSeconds > 0.0 ? std::min(1.0, secondsIntoRow / rowSeconds) : 0.0;
    }

private:
    int newestRow = 0;
    double secondsIntoRow = 0.0;
};
} // namespace

struct GPUSpectrumAnalyzer::Native
{
    Native(const GPUSpectrumOptions& optionsToUse, eacp::GPU::Device& deviceToUse)
        : options(optionsToUse)
        , device(deviceToUse)
        , size(options.isValid() ? options.fftSize : 0)
        , numBands(size > 0 ? options.numBands : 0)
        , numRows(size > 0 ? options.numHistoryRows : 0)
        , window(static_cast<std::size_t>(size))
        , fft(size, device)
        , windowed(device.makeBuffer(Detail::getFloatBytes(size)))
        , waveform(makeSilentBuffer(device, size))
        , levels(makeSilentBuffer(device, numBands))
        , peaks(makeSilentBuffer(device, numBands))
        , history(makeSilentBuffer(device, numBands * numRows))
        , energies(makeSilentBuffer(device, size > 0 ? numEnergies : 0))
    {
        if (fft.isValid())
            valid = prepare();
    }

    bool prepare()
    {
        prepareWindow();
        prepareBands();
        prepareHistory();
        prepareEnergies();

        return areUploadsValid() && windowed.isValid() && waveform.isValid()
               && levels.isValid() && peaks.isValid() && history.isValid()
               && energies.isValid() && windowKernel.isValid()
               && bandsKernel.isValid() && historyKernel.isValid()
               && energiesKernel.isValid();
    }

    bool areUploadsValid() const
    {
        return std::ranges::all_of(uploads,
                                   [](const SpectrumUpload& upload)
                                   { return upload.samples.isValid(); });
    }

    void prepareWindow()
    {
        windowKernel.waveform = waveform;
        windowKernel.windowed = windowed;
        windowKernel.radiansPerSample =
            static_cast<float>(2.0 * std::numbers::pi / size);
        windowKernel.scale = 2.f / static_cast<float>(size);
        windowKernel.prepare(device);
    }

    void prepareBands()
    {
        auto range = options.maxDecibels - options.minDecibels;

        bandsKernel.magnitudes = fft.getMagnitudes();
        bandsKernel.levels = levels;
        bandsKernel.peaks = peaks;
        bandsKernel.logEdgeRatio = static_cast<float>(getLogEdgeRatio());
        bandsKernel.lastBin = static_cast<float>(size / 2);
        bandsKernel.minDecibels = static_cast<float>(options.minDecibels);
        bandsKernel.levelsPerDecibel = static_cast<float>(1.0 / range);
        bandsKernel.prepare(device);
    }

    void prepareHistory()
    {
        historyKernel.levels = levels;
        historyKernel.history = history;
        historyKernel.numBands = static_cast<unsigned>(numBands);
        historyKernel.numRows = static_cast<unsigned>(numRows);
        historyKernel.prepare(device);
    }

    void prepareEnergies()
    {
        energiesKernel.levels = levels;
        energiesKernel.energies = energies;
        energiesKernel.numBands = static_cast<unsigned>(numBands);
        energiesKernel.midStart = getFirstBandFrom(spectrumMidFrequency);
        energiesKernel.trebleStart = getFirstBandFrom(spectrumTrebleFrequency);
        energiesKernel.prepare(device);
    }

    double getLogEdgeRatio() const noexcept
    {
        return std::log(options.maxFrequency / options.minFrequency)
               / options.numBands;
    }

    double getBandFrequency(int band) const noexcept
    {
        return options.minFrequency * std::exp((band + 0.5) * getLogEdgeRatio());
    }

    unsigned getFirstBandFrom(double frequency) const noexcept
    {
        auto band = 0;

        while (band < numBands && getBandFrequency(band) < frequency)
            ++band;

        return static_cast<unsigned>(band);
    }

    void addSamples(ConstChannel source, double sampleRateToUse) noexcept
    {
        if (sampleRate != sampleRateToUse)
        {
            sampleRate = sampleRateToUse;
            std::ranges::fill(window, 0.f);
            hasNewSamples = true;
        }

        for (auto i = std::max(0, source.size() - size); i < source.size(); ++i)
        {
            window[static_cast<std::size_t>(oldestSample)] =
                getFiniteSample(source[i]);
            oldestSample = (oldestSample + 1) % size;
            hasNewSamples = true;
        }
    }

    void encode(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        if (hasNewSamples)
            encodeTransform(pass);

        encodeBands(pass, deltaSeconds);
        encodeHistory(pass, deltaSeconds);
        Detail::dispatchInOrder(pass, energiesKernel, numEnergies);
    }

    void encodeTransform(eacp::GPU::ComputePass& pass)
    {
        windowKernel.samples = uploadWindow();
        Detail::dispatchInOrder(pass, windowKernel, size);
        fft.encode(pass, windowed);
        hasNewSamples = false;
    }

    const eacp::GPU::Buffer& uploadWindow()
    {
        auto& upload = uploads[static_cast<std::size_t>(nextUpload)];
        auto frame = device.frameIndex();
        auto isFree = frame >= upload.firstFreeFrame;
        auto numOldest = size - oldestSample;

        upload.write({window.data() + oldestSample, numOldest}, 0, isFree);
        upload.write({window.data(), oldestSample}, numOldest, isFree);

        upload.firstFreeFrame = frame + eacp::GPU::StreamingBuffers::framesInFlight;
        nextUpload = (nextUpload + 1) % numSpectrumUploads;
        return upload.samples;
    }

    void encodeBands(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        auto range = options.maxDecibels - options.minDecibels;
        auto peakFall = options.peakFallDecibelsPerSecond * deltaSeconds / range;

        bandsKernel.firstEdge =
            static_cast<float>(options.minFrequency * size / sampleRate);
        bandsKernel.attackKept =
            getKeptProportion(deltaSeconds, options.attackSeconds);
        bandsKernel.releaseKept =
            getKeptProportion(deltaSeconds, options.releaseSeconds);
        bandsKernel.peakFall = static_cast<float>(std::min(1.0, peakFall));
        Detail::dispatchInOrder(pass, bandsKernel, numBands);
    }

    void encodeHistory(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        auto numStarted =
            historyClock.advance(deltaSeconds, options.historyRowSeconds, numRows);
        auto numToWrite = std::max(1, numStarted);
        auto firstRow = historyClock.getNewestRow() + numRows - numToWrite + 1;

        historyKernel.firstRow = static_cast<unsigned>(firstRow % numRows);
        Detail::dispatchInOrder(pass, historyKernel, numBands * numToWrite);
    }

    GPUSpectrumOptions options;
    eacp::GPU::Device& device;
    int size = 0;
    int numBands = 0;
    int numRows = 0;
    bool valid = false;

    std::vector<float> window;
    int oldestSample = 0;
    double sampleRate = 48000.0;
    bool hasNewSamples = true;

    GPUFFT fft;
    std::array<SpectrumUpload, numSpectrumUploads> uploads {
        SpectrumUpload {device, size},
        SpectrumUpload {device, size},
        SpectrumUpload {device, size},
        SpectrumUpload {device, size}};
    int nextUpload = 0;
    SpectrumHistoryClock historyClock;

    eacp::GPU::Buffer windowed;
    eacp::GPU::Buffer waveform;
    eacp::GPU::Buffer levels;
    eacp::GPU::Buffer peaks;
    eacp::GPU::Buffer history;
    eacp::GPU::Buffer energies;

    Detail::GPUSpectrumWindowKernel windowKernel;
    Detail::GPUSpectrumBandsKernel bandsKernel;
    Detail::GPUSpectrumHistoryKernel historyKernel;
    Detail::GPUSpectrumEnergiesKernel energiesKernel;
};

static_assert(GPUSpectrumAnalyzer::numEnergies
              == Detail::GPUSpectrumEnergiesKernel::numEnergies);

bool GPUSpectrumOptions::isValid() const noexcept
{
    return GPUFFT::isSupportedSize(fftSize) && isSpectrumCount(numBands)
           && isSpectrumCount(numHistoryRows) && minFrequency > 0.0
           && isSpectrumRange(minFrequency, maxFrequency)
           && minDecibels >= lowestSpectrumDecibels
           && isSpectrumRange(minDecibels, maxDecibels)
           && isSpectrumRate(attackSeconds) && isSpectrumRate(releaseSeconds)
           && isSpectrumRate(peakFallDecibelsPerSecond)
           && isSpectrumRate(historyRowSeconds);
}

GPUSpectrumAnalyzer::GPUSpectrumAnalyzer(const GPUSpectrumOptions& optionsToUse,
                                         eacp::GPU::Device& device)
    : native(std::make_unique<Native>(optionsToUse, device))
{
}

GPUSpectrumAnalyzer::~GPUSpectrumAnalyzer() = default;

bool GPUSpectrumAnalyzer::isValid() const noexcept
{
    return native->valid;
}

const GPUSpectrumOptions& GPUSpectrumAnalyzer::getOptions() const noexcept
{
    return native->options;
}

double GPUSpectrumAnalyzer::getBandFrequency(int band) const noexcept
{
    return native->options.isValid() ? native->getBandFrequency(band) : 0.0;
}

void GPUSpectrumAnalyzer::addSamples(ConstChannel monoSamples,
                                     double sampleRate) noexcept
{
    if (isValid() && std::isfinite(sampleRate) && sampleRate > 0.0)
        native->addSamples(monoSamples, sampleRate);
}

void GPUSpectrumAnalyzer::encode(eacp::GPU::ComputePass& pass, double deltaSeconds)
{
    if (isValid())
        native->encode(pass, isSpectrumRate(deltaSeconds) ? deltaSeconds : 0.0);
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getLevels() const noexcept
{
    return native->levels;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getPeaks() const noexcept
{
    return native->peaks;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getHistory() const noexcept
{
    return native->history;
}

int GPUSpectrumAnalyzer::getNewestHistoryRow() const noexcept
{
    return native->historyClock.getNewestRow();
}

double GPUSpectrumAnalyzer::getHistoryRowProgress() const noexcept
{
    return native->historyClock.getProgress(native->options.historyRowSeconds);
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getWaveform() const noexcept
{
    return native->waveform;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getEnergies() const noexcept
{
    return native->energies;
}

} // namespace MakeASound
