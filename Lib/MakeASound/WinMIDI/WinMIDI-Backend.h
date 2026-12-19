#pragma once

#include <eacp/Core/Utils/WinInclude.h>
#include <mmsystem.h>

#include "../Common/Common.h"
#include "../MIDI/MidiInfo.h"
#include "../MIDI/MidiParser.h"
#include "../MIDI/MidiPortRegistry.h"
#include "../Devices/DeviceInfo.h"

#include <array>
#include <cstdint>
#include <string>

namespace MakeASound::WinMIDI
{

enum class Direction
{
    Input,
    Output
};

Error getError(MMRESULT result);

// `start` is steady_clock as of midiInStart.
MidiTimePoint toTimePoint(MidiTimePoint start, DWORD millisecondsSinceStart);

// 0 for a non-status byte, and for 0xF0, which arrives as MIM_LONGDATA.
int getShortMessageLength(std::uint8_t status);

// Returns how many bytes `packed` held.
int unpackShortMessage(DWORD packed, std::array<std::uint8_t, 3>& out);

// Also the port's identity (see README.md).
std::string getPortName(Direction direction, int portNumber);

int getPortCount(Direction direction);

Vector<MidiPortInfo> getPorts(Direction direction, MidiPortRegistry& registry);

} // namespace MakeASound::WinMIDI
