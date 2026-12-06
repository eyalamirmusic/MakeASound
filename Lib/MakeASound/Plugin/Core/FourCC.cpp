#include "FourCC.h"

#include <cstddef>

namespace MakeASound
{

FourCC FourCC::fromUint32(uint32_t code) noexcept
{
    auto result = FourCC {};

    for (auto i = 0; i < 4; ++i)
        result.chars[i] = static_cast<char>((code >> (24 - 8 * i)) & 0xff);

    return result;
}

std::optional<FourCC> FourCC::fromString(std::string_view text) noexcept
{
    if (text.size() != 4)
        return std::nullopt;

    auto result = FourCC {};

    for (auto i = 0; i < 4; ++i)
        result.chars[i] = text[static_cast<size_t>(i)];

    if (!result.isPrintable())
        return std::nullopt;

    return result;
}

std::string FourCC::toString() const
{
    return std::string(chars, 4);
}

bool FourCC::isPrintable() const noexcept
{
    for (auto c: chars)
    {
        const auto value = static_cast<unsigned char>(c);

        if (value < 0x20 || value >= 0x7f)
            return false;
    }

    return true;
}

} // namespace MakeASound
