#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace MakeASound
{

// A part of the meter below 1 counts as 1.
constexpr double quartersPerBar(int numerator, int denominator) noexcept
{
    return 4.0 * std::max(1, numerator) / std::max(1, denominator);
}

// Zero-based.
inline double barIndexFor(double ppq, double quartersInBar) noexcept
{
    constexpr auto barLineRoundingTolerance = 1e-9;
    return std::floor(ppq / quartersInBar + barLineRoundingTolerance);
}

inline double barStartFor(double ppq, double quartersInBar) noexcept
{
    return barIndexFor(ppq, quartersInBar) * quartersInBar;
}

// 0 without a positive sample rate and tempo.
constexpr double samplesPerQuarter(double sampleRate, double bpm) noexcept
{
    return sampleRate > 0.0 && bpm > 0.0 ? sampleRate * 60.0 / bpm : 0.0;
}

constexpr double secondsToQuarters(double seconds, double bpm) noexcept
{
    return seconds * bpm / 60.0;
}

// 0 without a positive tempo.
constexpr double quartersToSeconds(double quarters, double bpm) noexcept
{
    return bpm > 0.0 ? quarters * 60.0 / bpm : 0.0;
}

struct TimeSignature
{
    int numerator = 4;
    int denominator = 4;
};

// The host's transport for the block. Unsupplied fields hold safe defaults.
struct Playhead
{
    // False with no host at all (a device stream, a standalone app).
    bool isValid = false;

    bool isPlaying = false;
    bool isRecording = false;
    bool isLooping = false;

    // Samples since project start.
    int64_t sampleTime = 0;

    // Quarter notes since project start.
    double ppqPosition = 0.0;
    double barStartPpq = 0.0;

    double bpm = 120.0;
    TimeSignature timeSignature {};

    // In quarter notes; meaningful only while `isLooping`.
    double loopStartPpq = 0.0;
    double loopEndPpq = 0.0;

    // Which musical fields the host supplied; all false from nothingSupplied().
    bool hasTempo = true;
    bool hasTimeSignature = true;
    bool hasPpqPosition = true;
    bool hasBarStart = true;
    bool hasLoopPoints = true;

    // Each setter marks its field supplied and the playhead valid.
    constexpr void setTempo(double newBpm) noexcept
    {
        bpm = newBpm;
        hasTempo = true;
        isValid = true;
    }

    constexpr void setTimeSignature(int numerator, int denominator) noexcept
    {
        timeSignature = {numerator, denominator};
        hasTimeSignature = true;
        isValid = true;
    }

    constexpr void setPpqPosition(double ppq) noexcept
    {
        ppqPosition = ppq;
        hasPpqPosition = true;
        isValid = true;
    }

    constexpr void setBarStart(double ppq) noexcept
    {
        barStartPpq = ppq;
        hasBarStart = true;
        isValid = true;
    }

    constexpr void setLoopPoints(double startPpq, double endPpq) noexcept
    {
        loopStartPpq = startPpq;
        loopEndPpq = endPpq;
        hasLoopPoints = true;
        isValid = true;
    }

    // Where a format adapter starts before marking what its host gives.
    static constexpr Playhead nothingSupplied() noexcept
    {
        auto playhead = Playhead {};
        playhead.hasTempo = false;
        playhead.hasTimeSignature = false;
        playhead.hasPpqPosition = false;
        playhead.hasBarStart = false;
        playhead.hasLoopPoints = false;
        return playhead;
    }

    // Unsupplied or out-of-range fields unmarked and back at their defaults: what
    // a host hands a plugin it hosts.
    constexpr Playhead withSafeDefaults() const noexcept
    {
        constexpr auto defaults = Playhead {};
        auto playhead = *this;

        if (!(bpm > 0.0 && bpm <= 1.0e6))
            playhead.hasTempo = false;

        if (timeSignature.numerator < 1 || timeSignature.denominator < 1)
            playhead.hasTimeSignature = false;

        if (!playhead.hasTempo)
            playhead.bpm = defaults.bpm;

        if (!playhead.hasTimeSignature)
            playhead.timeSignature = defaults.timeSignature;

        if (!playhead.hasPpqPosition)
            playhead.ppqPosition = defaults.ppqPosition;

        if (!playhead.hasBarStart)
            playhead.barStartPpq = defaults.barStartPpq;

        if (!playhead.hasLoopPoints)
        {
            playhead.loopStartPpq = defaults.loopStartPpq;
            playhead.loopEndPpq = defaults.loopEndPpq;
        }

        return playhead;
    }
};

} // namespace MakeASound
