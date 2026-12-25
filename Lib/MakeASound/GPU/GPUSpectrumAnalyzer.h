#pragma once

#include "../Audio/Channel.h"

#include <eacp/GPU/GPU.h>

#include <memory>

namespace MakeASound
{

struct GPUSpectrumOptions
{
    // False for an unsupported FFT size, an empty or infinite range, a count outside
    // 1 to 4096, a negative time or a minDecibels below -200.
    bool isValid() const noexcept;

    int fftSize = 4096;

    // Spaced evenly in log frequency from minFrequency to maxFrequency, in Hz.
    int numBands = 128;
    double minFrequency = 20.0;
    double maxFrequency = 20000.0;

    // Levels 0 and 1. A full-scale sine reads 0 dB.
    double minDecibels = -90.0;
    double maxDecibels = 0.0;

    // Time constants.
    double attackSeconds = 0.01;
    double releaseSeconds = 0.25;
    double peakFallDecibelsPerSecond = 12.0;

    int numHistoryRows = 128;

    // 0 starts a row on every encode.
    double historyRowSeconds = 1.0 / 60.0;
};

// Smoothed log-frequency bands of a live signal, in storage buffers for a render pass
// to draw. Used on the device's thread only.
class GPUSpectrumAnalyzer
{
public:
    static constexpr int numEnergies = 4;

    // Allocates and compiles. The device must outlive it; after the device is restored
    // (GPUView::onDeviceRestored), make a new one.
    explicit GPUSpectrumAnalyzer(
        const GPUSpectrumOptions& optionsToUse = {},
        eacp::GPU::Device& device = eacp::GPU::Device::shared());
    ~GPUSpectrumAnalyzer();

    // False with invalid options or an invalid device.
    bool isValid() const noexcept;
    const GPUSpectrumOptions& getOptions() const noexcept;

    // The geometric centre, in Hz.
    double getBandFrequency(int band) const noexcept;

    // Keeps the last fftSize samples. A new sample rate drops the older ones.
    void addSamples(ConstChannel monoSamples, double sampleRate) noexcept;

    // Records the analysis of the latest samples, submitting nothing. Never waits for
    // the GPU when called once per Frame. Records nothing unless isValid().
    void encode(eacp::GPU::ComputePass& pass, double deltaSeconds);

    // numBands floats each, from 0 to 1 over the decibel range.
    const eacp::GPU::Buffer& getLevels() const noexcept;
    const eacp::GPU::Buffer& getPeaks() const noexcept;

    // numHistoryRows rows of numBands levels, at row * numBands + band.
    const eacp::GPU::Buffer& getHistory() const noexcept;

    // Older rows are at (newest + numHistoryRows - age) % numHistoryRows.
    int getNewestHistoryRow() const noexcept;

    // From 0 to 1: how far the newest row is through historyRowSeconds.
    double getHistoryRowProgress() const noexcept;

    // The last fftSize samples, unwindowed, oldest first.
    const eacp::GPU::Buffer& getWaveform() const noexcept;

    // The mean levels below 250 Hz, up to 4 kHz, above it, and of all bands.
    const eacp::GPU::Buffer& getEnergies() const noexcept;

private:
    struct Native;
    std::unique_ptr<Native> native;
};

} // namespace MakeASound
