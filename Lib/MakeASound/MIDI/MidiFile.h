#pragma once

#include "../Common/Common.h"

#include <cstdint>
#include <vector>

namespace MakeASound::MIDI
{

// `time` is in ticks; `bytes` is the event in its stored form (see README.md).
struct TimedMessage
{
    double time = 0.0;
    std::vector<std::uint8_t> bytes;

    bool operator==(const TimedMessage&) const = default;

    bool isMeta() const noexcept;
    // -1 when this is not a meta event.
    int metaType() const noexcept;
    bool isEndOfTrack() const noexcept;
    bool isTempo() const noexcept;
    bool isTimeSignature() const noexcept;
    // F0 or F7.
    bool isSysEx() const noexcept;

    // 0 unless isTempo().
    int microsecondsPerQuarterNote() const noexcept;
    // 0 unless isTimeSignature().
    int timeSignatureNumerator() const noexcept;
    int timeSignatureDenominator() const noexcept;

    static TimedMessage
        meta(double time, int type, Span<const std::uint8_t> data = {});
    static TimedMessage endOfTrack(double time);
    static TimedMessage tempo(double time, int microsecondsPerQuarterNote);
    // `denominator` is a power of two.
    static TimedMessage timeSignature(double time,
                                      int numerator,
                                      int denominator,
                                      int clocksPerClick = 24,
                                      int thirtySecondsPerQuarter = 8);
};

struct Track
{
    std::vector<TimedMessage> events;

    bool operator==(const Track&) const = default;
};

struct TempoEvent
{
    TimedMessage message;
    double seconds = 0.0;

    bool operator==(const TempoEvent&) const = default;
};

// Ordered by tick; at one tick, tempos before time signatures, each in track order.
struct TempoMap
{
    int timeFormat = 480;
    std::vector<TempoEvent> events;

    bool operator==(const TempoMap&) const = default;

    // 120 bpm before the first tempo. A time format of 0 returns `ticks`.
    double ticksToSeconds(double ticks) const noexcept;
};

// (-framesPerSecond << 8) | ticksPerFrame: smpteTimeFormat(25, 40) == -6360.
int smpteTimeFormat(int framesPerSecond, int ticksPerFrame) noexcept;

// Not realtime: everything here may allocate. Read and write rules: README.md.
struct File
{
    // Positive: ticks per quarter note. Negative: SMPTE (see smpteTimeFormat).
    int timeFormat = 480;

    // As last read. writeTo takes its own `type`.
    int fileType = 1;

    std::vector<Track> tracks;

    bool operator==(const File&) const = default;

    // False, and the File untouched, when the header is not usable.
    bool readFrom(Span<const std::uint8_t> data);

    // Appends. `type` -1 means `fileType`. False, nothing appended, for an
    // unwritable type, time format or track count.
    bool writeTo(std::vector<std::uint8_t>& out, int type = -1) const;

    // Empty when writeTo would fail.
    std::vector<std::uint8_t> toBytes(int type = -1) const;

    TempoMap tempoMap() const;

    // Builds the tempo map on every call: for many, call tempoMap() once.
    double ticksToSeconds(double ticks) const;
};

} // namespace MakeASound::MIDI
