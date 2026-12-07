#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace MakeASound
{

// Quarter notes in a bar of numerator/denominator, each part at least 1.
constexpr double quartersPerBar(int numerator, int denominator) noexcept
{
    return 4.0 * std::max(1, numerator) / std::max(1, denominator);
}

// The zero-based bar a position falls in. The epsilon keeps a position a
// rounding error short of a bar line in the new bar.
inline double barIndexFor(double ppq, double quartersInBar) noexcept
{
    return std::floor(ppq / quartersInBar + 1e-9);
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

// The host's transport for the current block. Fields the host does not supply
// keep their defaults, so a processor reads them unconditionally; `isValid` is
// false where there is no host at all (a device stream, a standalone app).
struct Playhead
{
    bool isValid = false;

    bool isPlaying = false;
    bool isRecording = false;
    bool isLooping = false;

    // Samples since project start.
    int64_t sampleTime = 0;

    // Quarter notes since project start, and the quarter note the current bar
    // began on.
    double ppqPosition = 0.0;
    double barStartPpq = 0.0;

    double bpm = 120.0;
    TimeSignature timeSignature {};

    // In quarter notes; meaningful only while `isLooping`.
    double loopStartPpq = 0.0;
    double loopEndPpq = 0.0;

    // Which of the musical fields the host supplied. True by default, so a host
    // that fills a Playhead by hand supplies what it set; a format adapter that
    // reads a host starts from nothingSupplied() and marks each field its host
    // gave. A field not supplied keeps its safe default above (120 BPM, 4/4,
    // position, bar start and loop 0), so code that never reads a flag still
    // divides by no zero tempo and meets no 0/0 meter; an adapter also treats a
    // host's tempo or time signature of 0 as not supplied. A hosted plugin is
    // told what is marked as valid (VST3's ProcessContext validity flags, CLAP's
    // transport flags) and the defaults for the rest; an Audio Unit, whose
    // callbacks have no flags, is answered with the defaults.
    bool hasTempo = true;
    bool hasTimeSignature = true;
    bool hasPpqPosition = true;
    bool hasBarStart = true;
    bool hasLoopPoints = true;

    // A host supplied the field: each setter marks it, and the playhead valid.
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

    // Not valid, and supplying none of the musical fields until marked; every
    // value is its default.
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

    // This playhead with every field it does not supply back at its default,
    // and a tempo that is not positive and finite, or a time signature with a
    // part below 1, unmarked and back at its default too. What a host hands a
    // plugin it hosts.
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
