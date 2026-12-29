// No SDK header, so no VST3Common.h either: nothing here can reach the
// setState/getState rename, in a unity chunk or out of one.
#include "VST3Strings.h"

#include <eacp/Core/Utils/Strings.h>

#include <algorithm>

namespace MakeASound::Hosting::VST3Strings
{

namespace
{
bool isHighSurrogate(char16_t unit) noexcept
{
    return unit >= 0xd800 && unit <= 0xdbff;
}
} // namespace

std::string toUtf8(const char16_t* text, int maxUnits)
{
    if (text == nullptr || maxUnits <= 0)
        return {};

    const auto* end = std::find(text, text + maxUnits, char16_t {0});
    return eacp::Strings::toUtf8({text, static_cast<size_t>(end - text)});
}

std::u16string toUtf16(std::string_view utf8)
{
    return eacp::Strings::toUtf16(utf8);
}

void copyTo(char16_t* destination, int capacity, std::string_view utf8)
{
    if (destination == nullptr || capacity <= 0)
        return;

    const auto utf16 = toUtf16(utf8);
    const auto size =
        static_cast<int>(std::min(utf16.size(), static_cast<size_t>(capacity)));
    auto length = std::min(size, capacity - 1);

    if (length < size && length > 0
        && isHighSurrogate(utf16[static_cast<size_t>(length - 1)]))
        --length;

    std::copy_n(utf16.data(), length, destination);
    destination[length] = 0;
}

} // namespace MakeASound::Hosting::VST3Strings
