#include "VST3Common.h"
#include "Text.h"

#include <eacp/Core/Utils/Strings.h>

#include <algorithm>

namespace MakeASound::VST3
{

namespace
{
constexpr auto maxUnits = 127;

bool isHighSurrogate(char16_t unit) noexcept
{
    return unit >= 0xd800 && unit <= 0xdbff;
}
} // namespace

void copyTo(Vst::String128 destination, std::string_view utf8)
{
    auto utf16 = eacp::Strings::toUtf16(utf8);
    auto length = std::min(static_cast<int>(utf16.size()), maxUnits);

    if (length < static_cast<int>(utf16.size()) && length > 0
        && isHighSurrogate(utf16[static_cast<size_t>(length - 1)]))
        --length;

    std::copy_n(utf16.data(), length, destination);
    destination[length] = 0;
}

std::string toUtf8(const Vst::TChar* text, int size)
{
    const auto* end = std::find(text, text + size, Vst::TChar {0});
    return eacp::Strings::toUtf8({text, static_cast<size_t>(end - text)});
}

std::string terminatedToUtf8(const Vst::TChar* text)
{
    if (text == nullptr)
        return {};

    return eacp::Strings::toUtf8(std::u16string_view {text});
}

} // namespace MakeASound::VST3
