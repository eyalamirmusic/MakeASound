#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// ASCII text helpers: names, units, file extensions and the like, matched the way
// a user types them, independent of the C locale.
namespace MakeASound::Text
{

constexpr auto whitespace = std::string_view {" \t\n\v\f\r"};

char toLower(char c) noexcept;

bool equalsIgnoringCase(std::string_view a, std::string_view b) noexcept;
bool containsIgnoringCase(std::string_view text, std::string_view part) noexcept;
bool endsWithIgnoringCase(std::string_view text, std::string_view suffix) noexcept;

std::string_view trimmed(std::string_view text,
                         std::string_view chars = whitespace) noexcept;

// Escaped for XML text and attribute values. XML 1.0 has no form for the
// control characters other than tab, newline and return, so those become '?'.
std::string escapeXml(std::string_view text);

// Two hex digits a byte, separated by spaces: "0a ff".
std::string hexBytes(std::span<const std::uint8_t> bytes, bool upperCase = false);

} // namespace MakeASound::Text
