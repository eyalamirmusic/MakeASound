#pragma once

namespace MakeASound::DSP::Detail
{

// Every row holds a multiple of this many taps, whole vectors for any kernel.
constexpr auto sincTapsMultiple = 32;

struct SincTable
{
    // One per phase. Interpolated phases have one row more.
    const float* const* rows = nullptr;
    int numTaps = 0;
    int numPhases = 0;

    // Target frame n is n * phaseStep phases into the source when these are exact,
    // and n * sourceRate / targetRate source frames in when they are not.
    bool exactPhases = false;
    int phaseStep = 0;
    double sourceRate = 0.0;
    double targetRate = 0.0;
};

struct SincKernel
{
    // Filters one channel, with silence past both ends of the source.
    void (*resample)(const SincTable& table,
                     const float* source,
                     int numSourceFrames,
                     float* target,
                     int numTargetFrames) noexcept = nullptr;
};

namespace
{
inline double getInterpolatedSincPosition(double targetFrame,
                                          double sourceRate,
                                          double targetRate) noexcept
{
    return targetFrame * sourceRate / targetRate;
}
} // namespace

} // namespace MakeASound::DSP::Detail
