#pragma once

#include "../Audio/Buffer.h"

#include <cstdint>

namespace MakeASound::DSP
{

struct SincQuality
{
    // Per side, counted at the lower of the two rates.
    int zeroCrossings = 64;
    double stopbandDecibels = 110.0;

    static SincQuality fast() noexcept { return {16, 70.0}; }
    static SincQuality balanced() noexcept { return {32, 96.0}; }
    static SincQuality high() noexcept { return {}; }
    static SincQuality best() noexcept { return {128, 130.0}; }
};

// Converts whole waves. One instance can serve several threads at once.
class SincResampler
{
public:
    // Allocates. With a rate that is not positive, every result is silent.
    SincResampler(double sourceRateToUse,
                  double targetRateToUse,
                  const SincQuality& quality = {});

    int getNumOutputFrames(int numSourceFrames) const noexcept;

    // Allocation-free. Fills target, whose frame n is the source at n / targetRate
    // seconds, with silence past both ends. The two must not overlap.
    void resample(const Buffer& source, Buffer& target) const noexcept;

private:
    struct SourcePosition
    {
        std::int64_t frame = 0;
        int row = 0;
        float blend = 0.f;
    };

    bool hasValidRates() const noexcept { return sourceRate > 0.0; }

    void choosePhases(double cutoff, double stopbandDecibels);
    double getInterpolatedPosition(std::int64_t outputFrame) const noexcept;
    std::int64_t countExactFrames(int numSourceFrames) const noexcept;
    std::int64_t countInterpolatedFrames(int numSourceFrames) const noexcept;
    SourcePosition getSourcePosition(int outputFrame) const noexcept;

    float filter(ConstChannel source, const SourcePosition& position) const noexcept;
    float filterInside(const float* window,
                       const SourcePosition& position) const noexcept;
    float filterAcrossEdge(ConstChannel source,
                           std::int64_t start,
                           const SourcePosition& position) const noexcept;

    Buffer phaseRows;
    double sourceRate = 0.0;
    double targetRate = 0.0;
    int numTaps = 0;
    int numPhases = 0;
    int phaseStep = 0;
    bool exactPhases = false;
};

// Allocates its result, getNumOutputFrames() long.
Buffer resample(const Buffer& source,
                double sourceRate,
                double targetRate,
                const SincQuality& quality = {});

} // namespace MakeASound::DSP
