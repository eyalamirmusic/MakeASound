#pragma once

#include "VST3Common.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

namespace MakeASound::VST3
{

// UTF-8 into a host string buffer, truncated to 127 code units.
void copyTo(Vst::String128 destination, std::string_view utf8);

// Reads up to a terminator, or `size` units when there is none.
std::string toUtf8(const Vst::TChar* text, int size);
std::string terminatedToUtf8(const Vst::TChar* text);

template <std::size_t Size>
std::string toUtf8(const Vst::TChar (&text)[Size])
{
    return toUtf8(text, static_cast<int>(Size));
}

// Constrained so that an array never decays into this unbounded read.
template <typename Pointer>
    requires std::is_pointer_v<Pointer>
std::string toUtf8(const Pointer& text)
{
    return terminatedToUtf8(text);
}

} // namespace MakeASound::VST3
