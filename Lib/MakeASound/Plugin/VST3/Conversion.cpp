#include "VST3Common.h"
#include "Conversion.h"
#include "LegacyMIDI.h"
#include "Text.h"
#include "../../MIDI/MidiValues.h"

#include "pluginterfaces/vst/ivstchannelcontextinfo.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

#include <algorithm>
#include <cmath>

namespace MakeASound::VST3
{

namespace
{
using Context = Vst::ProcessContext;

void legacyCC(
    Vst::Event& out, int controller, int channel, int value, int value2 = 0) noexcept
{
    out.type = Vst::Event::kLegacyMIDICCOutEvent;
    out.midiCCOut.controlNumber = static_cast<Steinberg::uint8>(controller);
    out.midiCCOut.channel = static_cast<Steinberg::int8>(channel);
    out.midiCCOut.value = static_cast<Steinberg::int8>(value);
    out.midiCCOut.value2 = static_cast<Steinberg::int8>(value2);
}
} // namespace

Playhead toPlayhead(const Vst::ProcessContext& context) noexcept
{
    auto playhead = Playhead::nothingSupplied();
    auto has = [&](Steinberg::uint32 flag) { return (context.state & flag) != 0; };

    playhead.isValid = true;
    playhead.isPlaying = has(Context::kPlaying);
    playhead.isRecording = has(Context::kRecording);
    playhead.isLooping = has(Context::kCycleActive);
    playhead.sampleTime = context.projectTimeSamples;

    if (has(Context::kProjectTimeMusicValid))
        playhead.setPpqPosition(context.projectTimeMusic);

    if (has(Context::kBarPositionValid))
        playhead.setBarStart(context.barPositionMusic);

    if (has(Context::kTempoValid))
        playhead.setTempo(context.tempo);

    if (has(Context::kTimeSigValid))
        playhead.setTimeSignature(context.timeSigNumerator,
                                  context.timeSigDenominator);

    if (has(Context::kCycleValid))
        playhead.setLoopPoints(context.cycleStartMusic, context.cycleEndMusic);

    // A tempo of 0 or a 0/x meter, flagged valid or not, is not supplied.
    return playhead.withSafeDefaults();
}

bool fromVst3(const Vst::Event& in, MIDI::Event& out) noexcept
{
    auto offset = static_cast<int>(in.sampleOffset);

    switch (in.type)
    {
        case Vst::Event::kNoteOnEvent:
            out = MIDI::Event::noteOn(
                in.noteOn.channel, in.noteOn.pitch, in.noteOn.velocity, offset);
            return true;

        case Vst::Event::kNoteOffEvent:
            out = MIDI::Event::noteOff(
                in.noteOff.channel, in.noteOff.pitch, in.noteOff.velocity, offset);
            return true;

        case Vst::Event::kPolyPressureEvent:
            out = MIDI::Event::polyAftertouch(in.polyPressure.channel,
                                              in.polyPressure.pitch,
                                              in.polyPressure.pressure,
                                              offset);
            return true;

        case Vst::Event::kDataEvent:
        {
            if (in.data.type != Vst::DataEvent::kMidiSysEx)
                return false;

            // Any length: a long one refers to the host's bytes until
            // pushMidiIn copies it into the bus's arena.
            auto sysEx = MIDI::Event::checkedSysExReferring(
                in.data.bytes, in.data.size, offset);

            if (!sysEx)
                return false;

            out = *sysEx;
            return true;
        }

        case Vst::Event::kLegacyMIDICCOutEvent:
        {
            auto converted = fromLegacyCC(in.midiCCOut, offset);

            if (!converted)
                return false;

            out = *converted;
            return true;
        }

        default:
            return false;
    }
}

bool toVst3(const MIDI::Event& in, int bus, Vst::Event& out) noexcept
{
    out = {};
    out.busIndex = bus;
    out.sampleOffset = in.sampleOffset;

    auto channel = static_cast<Steinberg::int16>(in.channel);

    return in.visit(MIDI::overloaded {
        [&](const MIDI::NoteOn& note)
        {
            out.type = Vst::Event::kNoteOnEvent;
            out.noteOn.channel = channel;
            out.noteOn.pitch = static_cast<Steinberg::int16>(note.pitch);
            out.noteOn.velocity = note.velocity;
            out.noteOn.noteId = -1;
            return true;
        },
        [&](const MIDI::NoteOff& note)
        {
            out.type = Vst::Event::kNoteOffEvent;
            out.noteOff.channel = channel;
            out.noteOff.pitch = static_cast<Steinberg::int16>(note.pitch);
            out.noteOff.velocity = note.velocity;
            out.noteOff.noteId = -1;
            return true;
        },
        [&](const MIDI::PolyAftertouch& pressure)
        {
            out.type = Vst::Event::kPolyPressureEvent;
            out.polyPressure.channel = channel;
            out.polyPressure.pitch = static_cast<Steinberg::int16>(pressure.pitch);
            out.polyPressure.pressure = pressure.pressure;
            out.polyPressure.noteId = -1;
            return true;
        },
        [&](const MIDI::ControlChange& cc)
        {
            legacyCC(out,
                     std::clamp(cc.controller, 0, 127),
                     channel,
                     MIDI::to7Bit(cc.value));
            return true;
        },
        [&](const MIDI::ChannelAftertouch& pressure)
        {
            legacyCC(
                out, Vst::kAfterTouch, channel, MIDI::to7Bit(pressure.pressure));
            return true;
        },
        [&](const MIDI::PitchBend& bend)
        {
            auto bytes = MIDI::bendToBytes(bend.value);
            legacyCC(out, Vst::kPitchBend, channel, bytes.lsb, bytes.msb);
            return true;
        },
        [&](const MIDI::ProgramChange& program)
        {
            legacyCC(out,
                     Vst::kCtrlProgramChange,
                     channel,
                     std::clamp(program.program, 0, 127));
            return true;
        },
        [&](const MIDI::SysEx& sysEx)
        {
            out.type = Vst::Event::kDataEvent;
            out.data.type = Vst::DataEvent::kMidiSysEx;
            out.data.size = static_cast<Steinberg::uint32>(sysEx.size);
            out.data.bytes = sysEx.bytes();
            return true;
        }});
}

MIDI::Event
    shadowEvent(const ShadowTarget& target, int sampleOffset, float value) noexcept
{
    switch (target.controller)
    {
        case Vst::kAfterTouch:
            return MIDI::Event::channelAftertouch(
                target.channel, value, sampleOffset);

        case Vst::kPitchBend:
            return MIDI::Event::pitchBend(
                target.channel, value * 2.f - 1.f, sampleOffset);

        case Vst::kCtrlProgramChange:
            return MIDI::Event::programChange(
                target.channel,
                static_cast<int>(std::lround(value * 127.f)),
                sampleOffset);

        default:
            return MIDI::Event::controlChange(
                target.channel, target.controller, value, sampleOffset);
    }
}

Vst::SpeakerArrangement arrangementFor(int numChannels) noexcept
{
    if (numChannels <= 0)
        return Vst::SpeakerArr::kEmpty;

    if (numChannels == 1)
        return Vst::SpeakerArr::kMono;

    if (numChannels == 2)
        return Vst::SpeakerArr::kStereo;

    if (numChannels >= 64)
        return ~Vst::SpeakerArrangement {0};

    return (Vst::SpeakerArrangement {1} << numChannels) - 1;
}

TrackInfo toTrackInfo(Vst::IAttributeList& list)
{
    namespace CC = Vst::ChannelContext;

    auto info = TrackInfo {.isValid = true};

    auto readString = [&](Vst::IAttributeList::AttrID key, std::string& out)
    {
        Vst::String128 text {};

        if (list.getString(key, text, sizeof(text)) == Steinberg::kResultTrue)
            out = toUtf8(text);
    };

    auto readInt = [&](Vst::IAttributeList::AttrID key, int& out)
    {
        auto value = Steinberg::int64 {};

        if (list.getInt(key, value) == Steinberg::kResultTrue)
            out = static_cast<int>(value);
    };

    readString(CC::kChannelNameKey, info.name);
    readString(CC::kChannelUIDKey, info.uid);
    readString(CC::kChannelIndexNamespaceKey, info.indexNamespace);
    readInt(CC::kChannelIndexKey, info.index);
    readInt(CC::kChannelIndexNamespaceOrderKey, info.namespaceOrder);

    if (auto value = Steinberg::int64 {};
        list.getInt(CC::kChannelColorKey, value) == Steinberg::kResultTrue)
    {
        auto spec = static_cast<CC::ColorSpec>(value);
        info.color = {.r = CC::GetRed(spec),
                      .g = CC::GetGreen(spec),
                      .b = CC::GetBlue(spec),
                      .a = CC::GetAlpha(spec)};
    }

    if (auto value = Steinberg::int64 {};
        list.getInt(CC::kChannelPluginLocationKey, value) == Steinberg::kResultTrue)
    {
        switch (value)
        {
            case CC::kPreVolumeFader:
                info.location = PluginLocation::PreVolumeFader;
                break;
            case CC::kPostVolumeFader:
                info.location = PluginLocation::PostVolumeFader;
                break;
            case CC::kUsedAsPanner:
                info.location = PluginLocation::UsedAsPanner;
                break;
            default:
                break;
        }
    }

    return info;
}

} // namespace MakeASound::VST3
