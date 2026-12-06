#pragma once

#include "../Plugin/Core/FourCC.h"

#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::Hosting
{

// An Audio Unit identifier, "type:subtype:manufacturer": three four-character
// codes of printable ASCII other than ':', joined by colons. This is what tells
// an identifier from a file path, which may hold colons but also slashes. A code
// may hold spaces ("aumu:dls :appl").
struct AudioUnitTriple
{
    static std::optional<AudioUnitTriple> parse(std::string_view text) noexcept;

    std::string toString() const;

    bool operator==(const AudioUnitTriple&) const = default;

    FourCC type;
    FourCC subtype;
    FourCC manufacturer;
};

} // namespace MakeASound::Hosting
