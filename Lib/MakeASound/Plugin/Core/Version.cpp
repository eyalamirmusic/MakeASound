#include "Version.h"

#include <algorithm>
#include <charconv>

namespace MakeASound
{

VersionParts parseVersion(std::string_view version) noexcept
{
    auto parts = VersionParts {};

    for (auto& part: parts)
    {
        auto dot = version.find('.');
        auto text = version.substr(0, dot);
        auto value = uint32_t {0};

        if (std::from_chars(text.data(), text.data() + text.size(), value).ec
            == std::errc {})
            part = value;

        if (dot == std::string_view::npos)
            break;

        version.remove_prefix(dot + 1);
    }

    return parts;
}

uint32_t packVersion(const VersionParts& parts, uint32_t majorLimit) noexcept
{
    constexpr auto partLimit = uint32_t {0xff};

    return std::min(parts[0], majorLimit) << 16 | std::min(parts[1], partLimit) << 8
           | std::min(parts[2], partLimit);
}

std::string versionString(uint32_t packed)
{
    return std::to_string((packed >> 16) & 0xffff) + "."
           + std::to_string((packed >> 8) & 0xff) + "."
           + std::to_string(packed & 0xff);
}

} // namespace MakeASound
