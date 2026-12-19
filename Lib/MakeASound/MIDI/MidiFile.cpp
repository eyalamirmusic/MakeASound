#include "MidiFile.h"
#include "../Common/ByteOrder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

namespace MakeASound::MIDI
{
namespace
{
using Bytes = std::vector<std::uint8_t>;

constexpr auto metaStatus = 0xFF;
constexpr auto sysExStatus = 0xF0;
constexpr auto sysExEscapeStatus = 0xF7;
constexpr auto endOfTrackType = 0x2F;
constexpr auto tempoType = 0x51;
constexpr auto timeSignatureType = 0x58;

constexpr auto headerId = "MThd";
constexpr auto trackId = "MTrk";
constexpr auto chunkHeaderSize = 8;
constexpr auto headerDataSize = 6;

constexpr auto maxDelta = std::int64_t {0x0FFFFFFF};
constexpr auto smpteDropFrameCode = 29;
constexpr auto dropFrameRate = 30000.0 / 1001.0;
constexpr auto maxTick = 9007199254740992.0;

std::uint8_t byte(std::uint32_t value) noexcept
{
    return static_cast<std::uint8_t>(value & 0xFF);
}

void append(Bytes& out, const std::uint8_t* first, const std::uint8_t* last)
{
    out.insert(out.end(), first, last);
}

void appendId(Bytes& out, const char* id)
{
    for (auto i = 0; i < 4; ++i)
        out.push_back(static_cast<std::uint8_t>(id[i]));
}

void appendBE16(Bytes& out, std::uint32_t value)
{
    out.resize(out.size() + 2);
    ByteOrder::storeU16BE(out.data() + out.size() - 2, value);
}

void appendBE32(Bytes& out, std::uint32_t value)
{
    out.resize(out.size() + 4);
    ByteOrder::storeU32BE(out.data() + out.size() - 4, value);
}

void appendVlq(Bytes& out, std::uint32_t value)
{
    std::uint8_t groups[5] = {};
    auto count = 0;

    do
    {
        groups[count++] = byte(value & 0x7F);
        value >>= 7;
    } while (value > 0);

    for (auto i = count - 1; i >= 0; --i)
        out.push_back(i > 0 ? byte(groups[i] | 0x80u) : groups[i]);
}

bool idIs(const std::uint8_t* bytes, const char* id) noexcept
{
    return std::memcmp(bytes, id, 4) == 0;
}

int dataByteCount(int status) noexcept
{
    if (status < 0xF0)
    {
        auto kind = status & 0xF0;
        return kind == 0xC0 || kind == 0xD0 ? 1 : 2;
    }

    if (status == 0xF1 || status == 0xF3)
        return 1;

    if (status == 0xF2)
        return 2;

    return 0;
}

bool timeBeforeNanLast(double a, double b) noexcept
{
    return !std::isnan(a) && (std::isnan(b) || a < b);
}

std::int64_t tickOf(double time) noexcept
{
    auto rounded = std::nearbyint(time);

    if (!(rounded > 0.0))
        return 0;

    return static_cast<std::int64_t>(std::min(rounded, maxTick));
}

struct MetaLayout
{
    std::size_t dataStart = 2;
    bool consistent = false;
};

MetaLayout metaLayout(const Bytes& bytes) noexcept
{
    auto length = std::size_t {0};
    auto position = std::size_t {2};

    for (auto i = 0; i < 4 && position < bytes.size(); ++i)
    {
        auto next = bytes[position++];
        length = (length << 7) | (next & 0x7Fu);

        if ((next & 0x80) == 0)
            return {position, position + length == bytes.size()};
    }

    return {};
}

bool writesAsEndOfTrack(const Bytes& bytes) noexcept
{
    return bytes.size() >= 2 && bytes[0] == metaStatus && bytes[1] == endOfTrackType
           && metaLayout(bytes).dataStart == bytes.size();
}

struct ChunkReader
{
    const std::uint8_t* data = nullptr;
    std::int64_t size = 0;
    std::int64_t position = 0;

    std::int64_t remaining() const noexcept { return size - position; }

    bool readVlq(std::uint32_t& value) noexcept
    {
        value = 0;

        for (auto i = 0; i < 4; ++i)
        {
            if (remaining() <= 0)
                return false;

            auto next = data[position++];
            value = (value << 7) | (next & 0x7Fu);

            if ((next & 0x80) == 0)
                return true;
        }

        return false;
    }

    bool take(Bytes& bytes, std::uint32_t count)
    {
        if (static_cast<std::int64_t>(count) > remaining())
            return false;

        auto first = data + position;
        append(bytes, first, first + count);
        position += count;
        return true;
    }
};

bool readEvent(ChunkReader& reader, int& runningStatus, Bytes& bytes)
{
    auto status = static_cast<int>(reader.data[reader.position]);

    if (status == metaStatus)
    {
        auto start = reader.position;
        reader.position += 1;

        if (reader.remaining() <= 0)
            return false;

        reader.position += 1;
        auto length = std::uint32_t {0};

        if (!reader.readVlq(length)
            || static_cast<std::int64_t>(length) > reader.remaining())
            return false;

        reader.position += length;
        append(bytes, reader.data + start, reader.data + reader.position);
        return true;
    }

    if (status == sysExStatus || status == sysExEscapeStatus)
    {
        reader.position += 1;
        auto length = std::uint32_t {0};

        if (!reader.readVlq(length))
            return false;

        bytes.push_back(static_cast<std::uint8_t>(status));
        return reader.take(bytes, length);
    }

    if (status >= 0x80)
    {
        reader.position += 1;

        if (status < 0xF0)
            runningStatus = status;
    }
    else if (runningStatus == 0)
    {
        return false;
    }
    else
    {
        status = runningStatus;
    }

    bytes.push_back(static_cast<std::uint8_t>(status));
    return reader.take(bytes, static_cast<std::uint32_t>(dataByteCount(status)));
}

Track readTrack(const std::uint8_t* data, std::int64_t size)
{
    auto track = Track {};
    auto reader = ChunkReader {data, size};
    auto tick = std::int64_t {0};
    auto runningStatus = 0;

    while (reader.remaining() > 0)
    {
        auto delta = std::uint32_t {0};

        if (!reader.readVlq(delta))
            break;

        tick += delta;

        if (reader.remaining() <= 0)
            break;

        auto message = TimedMessage {};
        message.time = static_cast<double>(tick);

        if (!readEvent(reader, runningStatus, message.bytes))
            break;

        auto ended = message.isEndOfTrack();
        track.events.push_back(std::move(message));

        if (ended)
            break;
    }

    return track;
}

class TrackWriter
{
public:
    explicit TrackWriter(Bytes& outToUse)
        : out(outToUse)
    {
        appendId(out, trackId);
        lengthAt = out.size();
        appendBE32(out, 0);
    }

    void add(const TimedMessage& message)
    {
        auto& bytes = message.bytes;

        if (bytes.empty())
            return;

        auto status = static_cast<int>(bytes[0]);

        if (status == metaStatus)
            addMeta(message);
        else if (status == sysExStatus || status == sysExEscapeStatus)
            addSysEx(message);
        else if (status >= 0x80)
            addShortMessage(message);
    }

    void finish()
    {
        if (!ended)
        {
            const std::uint8_t endOfTrack[] = {
                0x00, metaStatus, endOfTrackType, 0x00};
            append(out, std::begin(endOfTrack), std::end(endOfTrack));
        }

        auto length = static_cast<std::uint32_t>(out.size() - lengthAt - 4);
        ByteOrder::storeU32BE(out.data() + lengthAt, length);
    }

private:
    void addDelta(double time)
    {
        auto tick = tickOf(time);
        auto delta = std::clamp(tick - previousTick, std::int64_t {0}, maxDelta);
        previousTick = tick;
        appendVlq(out, static_cast<std::uint32_t>(delta));
    }

    void addMeta(const TimedMessage& message)
    {
        auto& bytes = message.bytes;

        if (bytes.size() < 2)
            return;

        auto layout = metaLayout(bytes);
        auto data = bytes.data() + layout.dataStart;
        auto last = bytes.data() + bytes.size();

        addDelta(message.time);

        if (layout.consistent)
        {
            append(out, bytes.data(), last);
        }
        else
        {
            out.push_back(bytes[0]);
            out.push_back(bytes[1]);
            appendVlq(out, static_cast<std::uint32_t>(last - data));
            append(out, data, last);
        }

        if (bytes[1] == endOfTrackType && data == last)
            ended = true;

        previousStatus = metaStatus;
    }

    void addSysEx(const TimedMessage& message)
    {
        auto& bytes = message.bytes;

        addDelta(message.time);
        out.push_back(bytes[0]);
        appendVlq(out, static_cast<std::uint32_t>(bytes.size() - 1));
        append(out, bytes.data() + 1, bytes.data() + bytes.size());
        previousStatus = bytes[0];
    }

    void addShortMessage(const TimedMessage& message)
    {
        auto& bytes = message.bytes;
        auto status = static_cast<int>(bytes[0]);
        auto dataBytes = dataByteCount(status);

        if (static_cast<int>(bytes.size()) - 1 < dataBytes)
            return;

        addDelta(message.time);

        auto isChannel = status <= 0xEF;
        auto first = bytes.data() + (isChannel && status == previousStatus ? 1 : 0);
        append(out, first, bytes.data() + 1 + dataBytes);

        previousStatus = status;
    }

    Bytes& out;
    std::size_t lengthAt = 0;
    std::int64_t previousTick = 0;
    int previousStatus = -1;
    bool ended = false;
};

void writeTrack(Bytes& out, const Track& track)
{
    auto writer = TrackWriter {out};

    for (auto& message: track.events)
        writer.add(message);

    writer.finish();
}

void writeMergedTrack(Bytes& out, const std::vector<Track>& tracks)
{
    auto merged = std::vector<const TimedMessage*> {};
    auto endTime = 0.0;
    auto first = true;

    for (auto& track: tracks)
    {
        for (auto& message: track.events)
        {
            if (!std::isnan(message.time) && (first || endTime < message.time))
            {
                endTime = message.time;
                first = false;
            }

            if (!writesAsEndOfTrack(message.bytes))
                merged.push_back(&message);
        }
    }

    std::stable_sort(merged.begin(),
                     merged.end(),
                     [](const TimedMessage* a, const TimedMessage* b)
                     { return timeBeforeNanLast(a->time, b->time); });

    auto writer = TrackWriter {out};

    for (auto message: merged)
        writer.add(*message);

    writer.add(TimedMessage::endOfTrack(endTime));
    writer.finish();
}

struct TempoWalk
{
    explicit TempoWalk(int ticksPerQuarterNote) noexcept
        : tickLength(1.0 / ticksPerQuarterNote)
        , secondsPerTick(0.5 * tickLength)
    {
    }

    double secondsAt(double ticks) const noexcept
    {
        return std::fma(ticks - lastTick, secondsPerTick, accumulated);
    }

    void pass(const TimedMessage& message) noexcept
    {
        accumulated = std::fma(message.time - lastTick, secondsPerTick, accumulated);
        lastTick = message.time;

        if (message.isTempo())
        {
            auto microseconds = message.microsecondsPerQuarterNote();
            secondsPerTick = tickLength * (microseconds / 1000000.0);
        }
    }

    double tickLength;
    double secondsPerTick;
    double accumulated = 0.0;
    double lastTick = 0.0;
};
} // namespace

bool TimedMessage::isMeta() const noexcept
{
    return bytes.size() >= 2 && bytes[0] == metaStatus;
}

int TimedMessage::metaType() const noexcept
{
    return isMeta() ? static_cast<int>(bytes[1]) : -1;
}

bool TimedMessage::isEndOfTrack() const noexcept
{
    return isMeta() && bytes[1] == endOfTrackType;
}

bool TimedMessage::isTempo() const noexcept
{
    return bytes.size() >= 6 && bytes[0] == metaStatus && bytes[1] == tempoType
           && bytes[2] == 3;
}

bool TimedMessage::isTimeSignature() const noexcept
{
    return bytes.size() >= 7 && bytes[0] == metaStatus
           && bytes[1] == timeSignatureType && bytes[2] == 4;
}

bool TimedMessage::isSysEx() const noexcept
{
    return !bytes.empty()
           && (bytes[0] == sysExStatus || bytes[0] == sysExEscapeStatus);
}

int TimedMessage::microsecondsPerQuarterNote() const noexcept
{
    if (!isTempo())
        return 0;

    return (static_cast<int>(bytes[3]) << 16) | (static_cast<int>(bytes[4]) << 8)
           | static_cast<int>(bytes[5]);
}

int TimedMessage::timeSignatureNumerator() const noexcept
{
    return isTimeSignature() ? static_cast<int>(bytes[3]) : 0;
}

int TimedMessage::timeSignatureDenominator() const noexcept
{
    if (!isTimeSignature() || bytes[4] > 30)
        return 0;

    return 1 << bytes[4];
}

TimedMessage TimedMessage::meta(double time, int type, Span<const std::uint8_t> data)
{
    auto message = TimedMessage {};
    message.time = time;
    message.bytes.push_back(metaStatus);
    message.bytes.push_back(static_cast<std::uint8_t>(type));
    appendVlq(message.bytes, static_cast<std::uint32_t>(data.getSize()));
    append(message.bytes, data.begin(), data.end());
    return message;
}

TimedMessage TimedMessage::endOfTrack(double time)
{
    return meta(time, endOfTrackType);
}

TimedMessage TimedMessage::tempo(double time, int microsecondsPerQuarterNote)
{
    auto value = static_cast<std::uint32_t>(microsecondsPerQuarterNote);
    const std::uint8_t data[] = {byte(value >> 16), byte(value >> 8), byte(value)};
    return meta(time, tempoType, Span<const std::uint8_t>(data));
}

TimedMessage TimedMessage::timeSignature(double time,
                                         int numerator,
                                         int denominator,
                                         int clocksPerClick,
                                         int thirtySecondsPerQuarter)
{
    auto power = 0;

    while (power < 30 && (1 << power) < denominator)
        ++power;

    const std::uint8_t data[] = {static_cast<std::uint8_t>(numerator),
                                 static_cast<std::uint8_t>(power),
                                 static_cast<std::uint8_t>(clocksPerClick),
                                 static_cast<std::uint8_t>(thirtySecondsPerQuarter)};
    return meta(time, timeSignatureType, Span<const std::uint8_t>(data));
}

double TempoMap::ticksToSeconds(double ticks) const noexcept
{
    if (timeFormat == 0)
        return ticks;

    if (timeFormat < 0)
    {
        auto frameCode = -(timeFormat >> 8);
        auto ticksPerFrame = timeFormat & 0xFF;
        auto rate = frameCode == smpteDropFrameCode ? dropFrameRate
                                                    : static_cast<double>(frameCode);
        return ticks / (rate * static_cast<double>(ticksPerFrame));
    }

    auto walk = TempoWalk {timeFormat};

    for (auto& event: events)
    {
        if (!(event.message.time < ticks))
            break;

        walk.pass(event.message);
    }

    return walk.secondsAt(ticks);
}

int smpteTimeFormat(int framesPerSecond, int ticksPerFrame) noexcept
{
    return (-framesPerSecond * 256) | ticksPerFrame;
}

bool File::readFrom(Span<const std::uint8_t> data)
{
    auto bytes = data.data();
    auto size = static_cast<std::int64_t>(data.getSize());

    if (size < chunkHeaderSize + headerDataSize || !idIs(bytes, headerId))
        return false;

    auto headerLength = static_cast<std::int64_t>(ByteOrder::loadU32BE(bytes + 4));

    if (headerLength < headerDataSize || chunkHeaderSize + headerLength > size)
        return false;

    auto format = static_cast<int>(ByteOrder::loadU16BE(bytes + 8));
    auto declaredTracks = static_cast<int>(ByteOrder::loadU16BE(bytes + 10));
    auto division = ByteOrder::loadU16BE(bytes + 12);
    auto isSmpte = (division & 0x8000) != 0;

    if (format > 2 || division == 0 || (isSmpte && (division & 0xFF) == 0))
        return false;

    auto readTracks = std::vector<Track> {};
    auto position = chunkHeaderSize + headerLength;

    while (static_cast<int>(readTracks.size()) < declaredTracks
           && size - position >= chunkHeaderSize)
    {
        auto chunk = bytes + position;
        auto declaredLength =
            static_cast<std::int64_t>(ByteOrder::loadU32BE(chunk + 4));
        position += chunkHeaderSize;

        auto length = std::min(declaredLength, size - position);

        if (idIs(chunk, trackId))
            readTracks.push_back(readTrack(bytes + position, length));

        position += length;
    }

    timeFormat = static_cast<int>(static_cast<std::int16_t>(division));
    fileType = format;
    tracks = std::move(readTracks);
    return true;
}

bool File::writeTo(std::vector<std::uint8_t>& out, int type) const
{
    if (type == -1)
        type = fileType;

    if (type < 0 || type > 2)
        return false;

    if (timeFormat == 0 || timeFormat < -32768 || timeFormat > 32767)
        return false;

    auto merge = type == 0 && tracks.size() != 1;

    if (!merge && tracks.size() > 65535)
        return false;

    auto trackCount = merge ? 1u : static_cast<std::uint32_t>(tracks.size());

    appendId(out, headerId);
    appendBE32(out, headerDataSize);
    appendBE16(out, static_cast<std::uint32_t>(type));
    appendBE16(out, trackCount);
    appendBE16(out, static_cast<std::uint32_t>(timeFormat) & 0xFFFF);

    if (merge)
    {
        writeMergedTrack(out, tracks);
        return true;
    }

    for (auto& track: tracks)
        writeTrack(out, track);

    return true;
}

std::vector<std::uint8_t> File::toBytes(int type) const
{
    auto out = std::vector<std::uint8_t> {};
    writeTo(out, type);
    return out;
}

TempoMap File::tempoMap() const
{
    auto map = TempoMap {};
    map.timeFormat = timeFormat;
    auto& events = map.events;

    for (auto& track: tracks)
        for (auto& message: track.events)
            if (message.isTempo())
                events.push_back({message, 0.0});

    for (auto& track: tracks)
        for (auto& message: track.events)
            if (message.isTimeSignature())
                events.push_back({message, 0.0});

    std::stable_sort(events.begin(),
                     events.end(),
                     [](const TempoEvent& a, const TempoEvent& b)
                     { return timeBeforeNanLast(a.message.time, b.message.time); });

    if (timeFormat <= 0)
    {
        for (auto& event: events)
            event.seconds = map.ticksToSeconds(event.message.time);

        return map;
    }

    auto walk = TempoWalk {timeFormat};
    auto count = events.size();

    for (auto start = std::size_t {0}; start < count;)
    {
        auto time = events[start].message.time;
        auto seconds = walk.secondsAt(time);
        auto end = start;

        while (end < count && (end == start || events[end].message.time == time))
            events[end++].seconds = seconds;

        for (auto i = start; i < end; ++i)
            walk.pass(events[i].message);

        start = end;
    }

    return map;
}

double File::ticksToSeconds(double ticks) const
{
    return tempoMap().ticksToSeconds(ticks);
}

} // namespace MakeASound::MIDI
