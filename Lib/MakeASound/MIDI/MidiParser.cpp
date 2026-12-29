#include "MidiParser.h"

namespace MakeASound
{

namespace
{
constexpr auto statusStart = std::uint8_t {0x80};
constexpr auto systemStart = std::uint8_t {0xF0};
constexpr auto realtimeStart = std::uint8_t {0xF8};

using namespace MidiStatus;

bool isUndefinedSystemCommon(std::uint8_t status) noexcept
{
    return status == 0xF4 || status == 0xF5;
}

bool isUndefinedRealtime(std::uint8_t status) noexcept
{
    return status == 0xF9 || status == 0xFD;
}

bool isUndefined(std::uint8_t status) noexcept
{
    return isUndefinedSystemCommon(status) || isUndefinedRealtime(status);
}
} // namespace

int midiMessageLength(std::uint8_t status) noexcept
{
    if (status < statusStart)
        return 0;

    if (status < systemStart)
    {
        auto kind = static_cast<std::uint8_t>(status & 0xF0);
        return (kind == 0xC0 || kind == 0xD0) ? 2 : 3;
    }

    if (isUndefined(status))
        return 0;

    if (status >= realtimeStart)
        return 1;

    switch (status)
    {
        case mtcQuarterFrame:
            return 2;
        case songPosition:
            return 3;
        case songSelect:
            return 2;
        case tuneRequest:
            return 1;
        default:
            return 0;
    }
}

MidiParser::MidiParser(Span<std::uint8_t> buffer) noexcept
    : sysExBuffer(buffer)
{
}

void MidiParser::setSysExBuffer(Span<std::uint8_t> buffer) noexcept
{
    sysExBuffer = buffer;
    reset();
}

void MidiParser::reset() noexcept
{
    pendingLength = 0;
    pendingExpected = 0;
    runningStatus = 0;
    inSysEx = false;
    sysExOverflowed = false;
    sysExLength = 0;
    sysExSeen = 0;
}

void MidiParser::setIgnoredTypes(bool clock, bool activeSense) noexcept
{
    ignoreClock = clock;
    ignoreActiveSense = activeSense;
}

void MidiParser::setSysExTimeout(Milliseconds timeout) noexcept
{
    sysExTimeout = timeout;
}

void MidiParser::feed(Span<const std::uint8_t> bytes,
                      MidiTimePoint timestamp,
                      MidiMessageSink onMessage,
                      MidiSysExDropSink onSysExDropped) noexcept
{
    if (inSysEx && timestamp - sysExActivity > sysExTimeout)
        dropSysEx(onSysExDropped);

    for (auto byte: bytes)
        parse(byte, timestamp, onMessage, onSysExDropped);
}

void MidiParser::parse(std::uint8_t byte,
                       MidiTimePoint timestamp,
                       const MidiMessageSink& onMessage,
                       const MidiSysExDropSink& onSysExDropped) noexcept
{
    if (byte >= realtimeStart)
    {
        if (isUndefined(byte))
            return;

        if ((byte == timingClock && ignoreClock)
            || (byte == activeSensing && ignoreActiveSense))
            return;

        emit(&byte, 1, timestamp, onMessage);
        return;
    }

    if (byte >= statusStart)
    {
        if (inSysEx)
        {
            if (byte == sysExEnd)
            {
                endSysEx(onMessage, onSysExDropped);
                return;
            }

            dropSysEx(onSysExDropped);
        }

        pendingLength = 0;

        if (byte == sysExStart)
        {
            runningStatus = 0;
            beginSysEx(timestamp);
            return;
        }

        auto isStraySystemByte = byte == sysExEnd || isUndefined(byte);

        if (isStraySystemByte)
        {
            runningStatus = 0;
            return;
        }

        runningStatus = byte < systemStart ? byte : std::uint8_t {0};

        auto length = midiMessageLength(byte);

        if (length == 1)
        {
            emit(&byte, 1, timestamp, onMessage);
            return;
        }

        pending[0] = byte;
        pendingLength = 1;
        pendingExpected = length;
        pendingTime = timestamp;
        return;
    }

    if (inSysEx)
    {
        appendSysEx(byte);
        sysExActivity = timestamp;
        return;
    }

    if (pendingLength == 0)
    {
        if (runningStatus == 0)
            return;

        pending[0] = runningStatus;
        pendingLength = 1;
        pendingExpected = midiMessageLength(runningStatus);
        pendingTime = timestamp;
    }

    pending[pendingLength++] = byte;

    if (pendingLength == pendingExpected)
    {
        emit(pending.data(), pendingLength, pendingTime, onMessage);
        pendingLength = 0;
    }
}

void MidiParser::beginSysEx(MidiTimePoint timestamp) noexcept
{
    inSysEx = true;
    sysExOverflowed = false;
    sysExLength = 0;
    sysExSeen = 0;
    sysExStartTime = timestamp;
    sysExActivity = timestamp;

    appendSysEx(sysExStart);
}

void MidiParser::appendSysEx(std::uint8_t byte) noexcept
{
    ++sysExSeen;

    if (sysExLength < sysExBuffer.size())
        sysExBuffer[sysExLength++] = byte;
    else
        sysExOverflowed = true;
}

void MidiParser::endSysEx(const MidiMessageSink& onMessage,
                          const MidiSysExDropSink& onSysExDropped) noexcept
{
    appendSysEx(sysExEnd);
    inSysEx = false;

    if (sysExOverflowed)
        onSysExDropped(sysExSeen);
    else
        emit(sysExBuffer.data(), sysExLength, sysExStartTime, onMessage);
}

void MidiParser::dropSysEx(const MidiSysExDropSink& onSysExDropped) noexcept
{
    inSysEx = false;
    onSysExDropped(sysExSeen);
}

void MidiParser::emit(const std::uint8_t* data,
                      int size,
                      MidiTimePoint timestamp,
                      const MidiMessageSink& onMessage) noexcept
{
    onMessage(MidiMessageView {Span<const std::uint8_t>(data, size), timestamp});
}

} // namespace MakeASound
