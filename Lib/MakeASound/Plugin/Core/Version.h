#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace MakeASound
{

using VersionParts = std::array<uint32_t, 3>;

// "major.minor.patch", each part the unsigned decimal at its start. A missing or
// unreadable part, or one past 32 bits, is 0; anything after the third is ignored.
VersionParts parseVersion(std::string_view version) noexcept;

// major << 16 | minor << 8 | patch, with major clamped to majorLimit and the
// others to 255. Each format's limit is shipped: never change one.
uint32_t packVersion(const VersionParts& parts, uint32_t majorLimit) noexcept;

// A version packed as 0xMMMMmmpp, as "major.minor.patch".
std::string versionString(uint32_t packed);

} // namespace MakeASound
