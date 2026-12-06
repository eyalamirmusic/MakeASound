#pragma once

#include "../Plugin/Core/FourCC.h"

#include <algorithm>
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
    static constexpr std::optional<AudioUnitTriple>
        parse(std::string_view text) noexcept
    {
        if (text.size() != 14 || text[4] != ':' || text[9] != ':'
            || std::count(text.begin(), text.end(), ':') != 2)
            return std::nullopt;

        auto type = FourCC::fromString(text.substr(0, 4));
        auto subtype = FourCC::fromString(text.substr(5, 4));
        auto manufacturer = FourCC::fromString(text.substr(10, 4));

        if (!type || !subtype || !manufacturer)
            return std::nullopt;

        return AudioUnitTriple {*type, *subtype, *manufacturer};
    }

    std::string toString() const
    {
        return type.toString() + ":" + subtype.toString() + ":"
               + manufacturer.toString();
    }

    constexpr bool operator==(const AudioUnitTriple&) const = default;

    FourCC type;
    FourCC subtype;
    FourCC manufacturer;
};

} // namespace MakeASound::Hosting
