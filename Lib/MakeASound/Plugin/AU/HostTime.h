#pragma once

#include "../../Audio/Playhead.h"

#include <cstdint>
#include <optional>

namespace MakeASound::AU
{

struct LoopPoints
{
    double startPpq = 0.0;
    double endPpq = 0.0;
};

struct HostTransport
{
    bool isPlaying = false;
    bool isRecording = false;
    bool isLooping = false;
    int64_t sampleTime = 0;
    std::optional<LoopPoints> loop;
};

// What an Audio Unit host's callbacks answered, AU v2's and AUv3's alike; each
// field set only when the host supplied it.
struct HostTime
{
    std::optional<double> ppqPosition;
    std::optional<double> tempo;
    std::optional<double> barStartPpq;
    std::optional<TimeSignature> timeSignature;
    std::optional<HostTransport> transport;
    std::optional<int64_t> streamSampleTime;
};

// The stream sample time counts only where the host has no transport.
constexpr Playhead playheadFrom(const HostTime& host) noexcept
{
    auto playhead = Playhead::nothingSupplied();

    if (host.ppqPosition)
        playhead.setPpqPosition(*host.ppqPosition);

    if (host.tempo)
    {
        playhead.isValid = true;

        if (*host.tempo > 0.0)
            playhead.setTempo(*host.tempo);
    }

    if (host.barStartPpq)
        playhead.setBarStart(*host.barStartPpq);

    if (host.timeSignature)
    {
        playhead.isValid = true;
        auto meter = *host.timeSignature;

        if (meter.numerator > 0 && meter.denominator > 0)
            playhead.setTimeSignature(meter.numerator, meter.denominator);
    }

    if (host.transport)
    {
        const auto& transport = *host.transport;
        playhead.isValid = true;
        playhead.isPlaying = transport.isPlaying;
        playhead.isRecording = transport.isRecording;
        playhead.isLooping = transport.isLooping;
        playhead.sampleTime = transport.sampleTime;

        if (transport.loop)
            playhead.setLoopPoints(transport.loop->startPpq, transport.loop->endPpq);
    }
    else if (host.streamSampleTime)
    {
        playhead.sampleTime = *host.streamSampleTime;
    }

    return playhead.withSafeDefaults();
}

} // namespace MakeASound::AU
