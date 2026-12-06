#pragma once

#include <algorithm>
#include <cmath>

// MIDI 1.0 data values to and from the normalised floats Event carries: 7-bit
// values over 0..127, pitch bend as 14 bits centred on 8192, over -1..1.
namespace MakeASound::MIDI
{

constexpr auto bendCentre = 8192;
constexpr auto max14Bit = 16383;

// Unchecked: a value past 0..127 scales past 0..1.
constexpr float from7Bit(int value) noexcept
{
    return static_cast<float>(value) / 127.f;
}

constexpr float clampedFrom7Bit(int value) noexcept
{
    return from7Bit(std::clamp(value, 0, 127));
}

inline int to7Bit(float normalized) noexcept
{
    return std::clamp(static_cast<int>(std::lround(normalized * 127.f)), 0, 127);
}

// Unchecked: a value past 0..16383 scales past -1..1.
constexpr float bendFrom14Bit(int raw) noexcept
{
    return static_cast<float>(raw - bendCentre) / bendCentre;
}

// Each byte masked to its 7 bits.
constexpr float bendFromBytes(int lsb, int msb) noexcept
{
    return bendFrom14Bit((lsb & 0x7F) | ((msb & 0x7F) << 7));
}

inline int bendTo14Bit(float bend) noexcept
{
    return std::clamp(
        static_cast<int>(std::lround(bend * bendCentre)) + bendCentre, 0, max14Bit);
}

struct DataBytes
{
    int lsb = 0;
    int msb = 0;
};

inline DataBytes bendToBytes(float bend) noexcept
{
    auto raw = bendTo14Bit(bend);
    return {raw & 0x7F, (raw >> 7) & 0x7F};
}

} // namespace MakeASound::MIDI
