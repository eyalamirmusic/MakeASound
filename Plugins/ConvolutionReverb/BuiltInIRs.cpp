#include "BuiltInIRs.h"

#include <ResEmbed/ResEmbed.h>

#include <array>
#include <cstdio>

namespace ConvolutionReverb
{
namespace
{
constexpr auto builtInIRs = std::array {
    BuiltInIR {"speaker-cabinet", "Speaker Cabinet", "SpeakerCabinet.flac", 0.05},
    BuiltInIR {"tight-ambience", "Tight Ambience", "TightAmbience.flac", 0.15},
    BuiltInIR {"small-room", "Small Room", "SmallRoom.flac", 0.4},
    BuiltInIR {"wooden-room", "Wooden Room", "WoodenRoom.flac", 0.7},
    BuiltInIR {"spring-tank", "Spring Tank", "SpringTank.flac", 1.2},
    BuiltInIR {"reverse-swell", "Reverse Swell", "ReverseSwell.flac", 1.5},
    BuiltInIR {"bright-plate", "Bright Plate", "BrightPlate.flac", 1.8},
    BuiltInIR {"chamber", "Chamber", "Chamber.flac", 2.4},
    BuiltInIR {"concert-hall", "Concert Hall", "ConcertHall.flac", 3.5},
    BuiltInIR {"cathedral", "Cathedral", "Cathedral.flac", 6.0}};
} // namespace

MakeASound::Span<const std::uint8_t> BuiltInIR::getFlac() const
{
    auto data = ResEmbed::get(std::string {fileName}, "ConvolutionReverb");
    return {data.data(), data.getSize()};
}

std::string BuiltInIR::getLabel() const
{
    auto length = std::array<char, 32> {};
    std::snprintf(length.data(), length.size(), " (%.2f s)", seconds);
    return std::string {name} + length.data();
}

MakeASound::Span<const BuiltInIR> getBuiltInIRs() noexcept
{
    return {builtInIRs.data(), static_cast<int>(builtInIRs.size())};
}

int findBuiltInIR(std::string_view id) noexcept
{
    for (auto index = 0; index < getBuiltInIRs().size(); ++index)
        if (getBuiltInIRs()[index].id == id)
            return index;

    return -1;
}

} // namespace ConvolutionReverb
