#pragma once

#include "GPUFFTKernels.h"

namespace MakeASound::Detail
{

// A Hann window scaled so that a sine's magnitude is its amplitude. Dispatched over
// the samples.
struct GPUSpectrumWindowKernel final : GPUFFTKernel
{
    GPUSpectrumWindowKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto sample = samples[thread];
        auto raisedCosine = 1.f - cos(toFloat(thread) * radiansPerSample);

        write(waveform, thread, sample);
        write(windowed, thread, sample * raisedCosine * scale);
    }

    Input samples;
    Output waveform;
    Output windowed;
    eacp::GPU::Uniform<eacp::GPU::Float> radiansPerSample;
    eacp::GPU::Uniform<eacp::GPU::Float> scale;

    EACP_SHADER(samples, waveform, windowed, radiansPerSample, scale)
};

// Dispatched over the bands. A band's magnitude is the highest point, between its two
// edges, of straight lines through the bins.
struct GPUSpectrumBandsKernel final : GPUFFTKernel
{
    using Float = eacp::GPU::Float;

    static constexpr auto smallestMagnitude = 1.0e-10f;

    GPUSpectrumBandsKernel() { compile(); }

    void define() override
    {
        auto band = threadId();
        auto lowerEdge = getEdge(toFloat(band));
        auto upperEdge = getEdge(toFloat(band) + 1.f);
        auto magnitude =
            select(lowerEdge < lastBin, getPeakBetween(lowerEdge, upperEdge), 0.f);

        auto decibels = 20.f * log10(max(magnitude, smallestMagnitude));
        auto target = clamp((decibels - minDecibels) * levelsPerDecibel, 0.f, 1.f);

        auto previous = levels[band];
        auto kept = select(target > previous, attackKept, releaseKept);
        auto level = mix(target, previous, kept);

        write(peaks, band, max(level, peaks[band] - peakFall));
        write(levels, band, level);
    }

    Float getEdge(const Float& index) const
    {
        return min(firstEdge * exp(index * logEdgeRatio), lastBin);
    }

    Float getMagnitudeAt(const Float& position) const
    {
        auto below = toUInt(position);
        auto above = toUInt(min(floor(position) + 1.f, lastBin));
        return mix(magnitudes[below], magnitudes[above], fract(position));
    }

    Float getPeakBetween(const Float& lowerEdge, const Float& upperEdge)
    {
        auto peak = var(max(getMagnitudeAt(lowerEdge), getMagnitudeAt(upperEdge)));
        auto bin = var(toUInt(ceil(lowerEdge)));
        auto lastBinInside = toUInt(upperEdge);

        auto includeBin = [&]
        {
            peak = max(peak.get(), magnitudes[bin.get()]);
            bin += 1u;
        };

        loop(bin.get() <= lastBinInside, includeBin);
        return peak.get();
    }

    Input magnitudes;
    Output levels;
    Output peaks;
    eacp::GPU::Uniform<Float> firstEdge;
    eacp::GPU::Uniform<Float> logEdgeRatio;
    eacp::GPU::Uniform<Float> lastBin;
    eacp::GPU::Uniform<Float> minDecibels;
    eacp::GPU::Uniform<Float> levelsPerDecibel;
    eacp::GPU::Uniform<Float> attackKept;
    eacp::GPU::Uniform<Float> releaseKept;
    eacp::GPU::Uniform<Float> peakFall;

    EACP_SHADER(magnitudes,
                levels,
                peaks,
                firstEdge,
                logEdgeRatio,
                lastBin,
                minDecibels,
                levelsPerDecibel,
                attackKept,
                releaseKept,
                peakFall)
};

// Dispatched over the bands times the rows to fill, from firstRow on.
struct GPUSpectrumHistoryKernel final : GPUFFTKernel
{
    GPUSpectrumHistoryKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto band = thread % numBands;
        auto row = (firstRow + thread / numBands) % numRows;

        write(history, row * numBands + band, levels[band]);
    }

    Input levels;
    Output history;
    eacp::GPU::Uniform<UInt> numBands;
    eacp::GPU::Uniform<UInt> numRows;
    eacp::GPU::Uniform<UInt> firstRow;

    EACP_SHADER(levels, history, numBands, numRows, firstRow)
};

// The mean level of the bass, mid and treble bands and of all bands. Dispatched over
// those four.
struct GPUSpectrumEnergiesKernel final : GPUFFTKernel
{
    static constexpr auto numEnergies = 4;

    GPUSpectrumEnergiesKernel() { compile(); }

    void define() override
    {
        auto energy = threadId();
        auto first = var(0u);
        auto end = var(numBands + 0u);

        ifThen(energy == 0u, [&] { end = midStart + 0u; });
        ifThen(energy == 1u,
               [&]
               {
                   first = midStart + 0u;
                   end = trebleStart + 0u;
               });
        ifThen(energy == 2u, [&] { first = trebleStart + 0u; });

        auto sum = var(0.f);
        auto band = var(first.get());

        auto addBand = [&]
        {
            sum += levels[band.get()];
            band += 1u;
        };

        loop(band.get() < end.get(), addBand);

        auto count = max(toFloat(end.get() - first.get()), 1.f);
        write(energies, energy, sum.get() / count);
    }

    Input levels;
    Output energies;
    eacp::GPU::Uniform<UInt> numBands;
    eacp::GPU::Uniform<UInt> midStart;
    eacp::GPU::Uniform<UInt> trebleStart;

    EACP_SHADER(levels, energies, numBands, midStart, trebleStart)
};

} // namespace MakeASound::Detail
