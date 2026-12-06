#include "MidiValues.h"

#include <algorithm>
#include <cmath>

namespace MakeASound::MIDI
{

namespace
{
constexpr auto bendCentre = 8192;
constexpr auto max14Bit = 16383;
} // namespace

float from7Bit(int value) noexcept
{
    return static_cast<float>(value) / 127.f;
}

float clampedFrom7Bit(int value) noexcept
{
    return from7Bit(std::clamp(value, 0, 127));
}

int to7Bit(float normalized) noexcept
{
    return std::clamp(static_cast<int>(std::lround(normalized * 127.f)), 0, 127);
}

float bendFrom14Bit(int raw) noexcept
{
    return static_cast<float>(raw - bendCentre) / bendCentre;
}

float bendFromBytes(int lsb, int msb) noexcept
{
    return bendFrom14Bit((lsb & 0x7F) | ((msb & 0x7F) << 7));
}

int bendTo14Bit(float bend) noexcept
{
    return std::clamp(
        static_cast<int>(std::lround(bend * bendCentre)) + bendCentre, 0, max14Bit);
}

DataBytes bendToBytes(float bend) noexcept
{
    auto raw = bendTo14Bit(bend);
    return {raw & 0x7F, (raw >> 7) & 0x7F};
}

} // namespace MakeASound::MIDI
