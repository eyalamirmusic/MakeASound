#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// ASCII only, independent of the C locale.
namespace MakeASound::Text
{

bool containsIgnoringCase(std::string_view text, std::string_view part) noexcept;

// Control characters other than tab, newline and return become '?'.
std::string escapeXml(std::string_view text);

// Two hex digits a byte, separated by spaces: "0a ff".
std::string hexBytes(std::span<const std::uint8_t> bytes, bool upperCase = false);

} // namespace MakeASound::Text
