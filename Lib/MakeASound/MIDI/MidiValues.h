#pragma once

// MIDI 1.0 data values to and from the normalised floats Event carries: 7-bit
// values over 0..127, pitch bend as 14 bits centred on 8192, over -1..1.
namespace MakeASound::MIDI
{

// Unchecked: a value past 0..127 scales past 0..1.
float from7Bit(int value) noexcept;
float clampedFrom7Bit(int value) noexcept;
int to7Bit(float normalized) noexcept;

// Unchecked: a value past 0..16383 scales past -1..1.
float bendFrom14Bit(int raw) noexcept;

// Each byte masked to its 7 bits.
float bendFromBytes(int lsb, int msb) noexcept;
int bendTo14Bit(float bend) noexcept;

struct DataBytes
{
    int lsb = 0;
    int msb = 0;
};

DataBytes bendToBytes(float bend) noexcept;

} // namespace MakeASound::MIDI
