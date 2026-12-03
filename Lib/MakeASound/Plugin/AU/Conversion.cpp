#include "Conversion.h"

#include <algorithm>
#include <limits>

namespace MakeASound::AU
{

Playhead readPlayhead(const au::AUBase& unit,
                      const HostCallbackInfo& callbacks,
                      const AudioTimeStamp& timestamp) noexcept
{
    auto playhead = Playhead::nothingSupplied();

    // A host may turn down a callback when it cannot supply every output asked
    // for, so after a refusal each output is asked for again alone.
    auto beat = Float64 {};
    auto tempo = Float64 {};
    auto beatAndTempo = unit.CallHostBeatAndTempo(&beat, &tempo) == noErr;
    auto hasBeat =
        beatAndTempo || unit.CallHostBeatAndTempo(&beat, nullptr) == noErr;
    auto hasTempo =
        beatAndTempo || unit.CallHostBeatAndTempo(nullptr, &tempo) == noErr;

    if (hasBeat)
    {
        playhead.isValid = true;
        playhead.ppqPosition = beat;
        playhead.hasPpqPosition = true;
    }

    if (hasTempo)
    {
        playhead.isValid = true;

        if (tempo > 0.0)
        {
            playhead.bpm = tempo;
            playhead.hasTempo = true;
        }
    }

    auto deltaToNextBeat = UInt32 {};
    auto numerator = Float32 {};
    auto denominator = UInt32 {};
    auto downBeat = Float64 {};
    auto musicalTime = unit.CallHostMusicalTimeLocation(
                           &deltaToNextBeat, &numerator, &denominator, &downBeat)
                       == noErr;
    auto hasDownBeat =
        musicalTime
        || unit.CallHostMusicalTimeLocation(nullptr, nullptr, nullptr, &downBeat)
               == noErr;
    auto hasMeter = musicalTime
                    || unit.CallHostMusicalTimeLocation(
                           nullptr, &numerator, &denominator, nullptr)
                           == noErr;

    if (hasDownBeat)
    {
        playhead.isValid = true;
        playhead.barStartPpq = downBeat;
        playhead.hasBarStart = true;
    }

    if (hasMeter)
    {
        playhead.isValid = true;

        if (numerator > 0.f && denominator > 0)
        {
            playhead.timeSignature = {static_cast<int>(numerator),
                                      static_cast<int>(denominator)};
            playhead.hasTimeSignature = true;
        }
    }

    auto isPlaying = Boolean {};
    auto isRecording = Boolean {};
    auto changed = Boolean {};
    auto sampleInTimeline = Float64 {};
    auto isCycling = Boolean {};
    auto cycleStart = Float64 {};
    auto cycleEnd = Float64 {};

    // The v1 callback has no recording field; JUCE's wrapper also falls back
    // to it only when the host has no v2.
    auto askTransport = [&](Float64* start, Float64* end)
    {
        return callbacks.transportStateProc2 != nullptr
                   ? callbacks.transportStateProc2(callbacks.hostUserData,
                                                   &isPlaying,
                                                   &isRecording,
                                                   &changed,
                                                   &sampleInTimeline,
                                                   &isCycling,
                                                   start,
                                                   end)
                   : unit.CallHostTransportState(&isPlaying,
                                                 &changed,
                                                 &sampleInTimeline,
                                                 &isCycling,
                                                 start,
                                                 end);
    };

    // The cycle's beats asked for first; a host with none to give is asked
    // again for the rest.
    auto withCycle = askTransport(&cycleStart, &cycleEnd) == noErr;
    auto transport = withCycle ? OSStatus {noErr} : askTransport(nullptr, nullptr);

    if (transport == noErr)
    {
        playhead.isValid = true;
        playhead.isPlaying = isPlaying != 0;
        playhead.isRecording = isRecording != 0;
        playhead.isLooping = isCycling != 0;
        playhead.sampleTime = static_cast<int64_t>(sampleInTimeline);

        if (withCycle)
        {
            playhead.loopStartPpq = cycleStart;
            playhead.loopEndPpq = cycleEnd;
            playhead.hasLoopPoints = true;
        }
    }
    else if ((timestamp.mFlags & kAudioTimeStampSampleTimeValid) != 0)
    {
        playhead.sampleTime = static_cast<int64_t>(timestamp.mSampleTime);
    }

    return playhead.withSafeDefaults();
}

float from7Bit(UInt8 value) noexcept
{
    return static_cast<float>(std::min<int>(value, 127)) / 127.f;
}

float fromPitchWheel(UInt8 lsb, UInt8 msb) noexcept
{
    auto raw = (lsb & 0x7f) | ((msb & 0x7f) << 7);
    return std::clamp(static_cast<float>(raw - 8192) / 8192.f, -1.f, 1.f);
}

std::optional<MIDI::Event> sysExEvent(const UInt8* data, UInt32 length) noexcept
{
    if (data == nullptr || length == 0
        || length > static_cast<UInt32>(std::numeric_limits<int>::max()))
        return std::nullopt;

    return MIDI::Event::sysExReferring(data, static_cast<int>(length));
}

MIDIPacket* addPacket(MIDIPacketList& list,
                      ByteCount capacity,
                      MIDIPacket* current,
                      const MIDI::Event& event) noexcept
{
    auto scratch = MIDI::RawBytes {};
    auto bytes = MIDI::wireBytes(event, scratch);

    if (bytes.size() <= 0)
        return current;

    auto offset = static_cast<MIDITimeStamp>(std::max(0, event.sampleOffset));

    return MIDIPacketListAdd(&list,
                             capacity,
                             current,
                             offset,
                             static_cast<ByteCount>(bytes.size()),
                             bytes.data());
}

} // namespace MakeASound::AU
