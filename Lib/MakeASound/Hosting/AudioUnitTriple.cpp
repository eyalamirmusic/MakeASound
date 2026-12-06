#include "AudioUnitTriple.h"

#include <algorithm>

namespace MakeASound::Hosting
{

std::optional<AudioUnitTriple> AudioUnitTriple::parse(std::string_view text) noexcept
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

std::string AudioUnitTriple::toString() const
{
    return type.toString() + ":" + subtype.toString() + ":"
           + manufacturer.toString();
}

} // namespace MakeASound::Hosting
