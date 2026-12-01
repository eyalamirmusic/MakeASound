#include "CommandLine.h"

namespace MakeASound::MSValidator
{

namespace
{
// What a POSIX shell takes literally outside quotes.
bool isPlain(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
           || c == '_' || c == '-' || c == '.' || c == '/' || c == ',' || c == ':'
           || c == '=' || c == '+' || c == '@' || c == '%';
}
} // namespace

// POSIX sh: single quotes take everything literally but a single quote, which
// closes the quotes, is escaped and reopens them: it's -> 'it'\''s'.
std::string quoteArgument(std::string_view argument)
{
    auto plain = !argument.empty();

    for (const auto c: argument)
        plain = plain && isPlain(c);

    if (plain)
        return std::string(argument);

    auto quoted = std::string("'");

    for (const auto c: argument)
    {
        if (c == '\'')
            quoted += "'\\''";
        else
            quoted += c;
    }

    return quoted + "'";
}

} // namespace MakeASound::MSValidator
