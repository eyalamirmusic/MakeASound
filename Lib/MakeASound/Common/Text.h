#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// ASCII text helpers: names, units, file extensions and the like, matched the way
// a user types them, independent of the C locale.
namespace MakeASound::Text
{

constexpr auto whitespace = std::string_view {" \t\n\v\f\r"};

constexpr char toLower(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

constexpr bool equalsIgnoringCase(std::string_view a, std::string_view b) noexcept
{
    return std::ranges::equal(
        a, b, [](char x, char y) { return toLower(x) == toLower(y); });
}

constexpr bool containsIgnoringCase(std::string_view text,
                                    std::string_view part) noexcept
{
    if (part.size() > text.size())
        return false;

    for (auto i = std::size_t {0}; i + part.size() <= text.size(); ++i)
        if (equalsIgnoringCase(text.substr(i, part.size()), part))
            return true;

    return false;
}

constexpr bool endsWithIgnoringCase(std::string_view text,
                                    std::string_view suffix) noexcept
{
    return suffix.size() <= text.size()
           && equalsIgnoringCase(text.substr(text.size() - suffix.size()), suffix);
}

constexpr std::string_view trimmed(std::string_view text,
                                   std::string_view chars = whitespace) noexcept
{
    const auto first = text.find_first_not_of(chars);

    if (first == std::string_view::npos)
        return {};

    return text.substr(first, text.find_last_not_of(chars) - first + 1);
}

// Escaped for XML text and attribute values. XML 1.0 has no form for the
// control characters other than tab, newline and return, so those become '?'.
inline std::string escapeXml(std::string_view text)
{
    auto escaped = std::string {};
    escaped.reserve(text.size());

    for (auto c: text)
    {
        switch (c)
        {
            case '&':
                escaped += "&amp;";
                break;
            case '<':
                escaped += "&lt;";
                break;
            case '>':
                escaped += "&gt;";
                break;
            case '"':
                escaped += "&quot;";
                break;
            case '\'':
                escaped += "&apos;";
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x20 && c != '\n' && c != '\t'
                    && c != '\r')
                    escaped += '?';
                else
                    escaped += c;
        }
    }

    return escaped;
}

// Two hex digits a byte, separated by spaces: "0a ff".
inline std::string hexBytes(std::span<const std::uint8_t> bytes,
                            bool upperCase = false)
{
    const auto* digits = upperCase ? "0123456789ABCDEF" : "0123456789abcdef";
    auto text = std::string {};
    text.reserve(bytes.size() * 3);

    for (auto byte: bytes)
    {
        if (!text.empty())
            text += ' ';

        text += digits[byte >> 4];
        text += digits[byte & 0x0F];
    }

    return text;
}

} // namespace MakeASound::Text
