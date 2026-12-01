#include "CommandLine.h"

namespace MakeASound::MSValidator
{

// The rules CommandLineToArgvW (and the MSVC runtime) read: an argument with
// no space, tab or double quote stands as it is; otherwise it is wrapped in
// double quotes, each quote inside escaped with a backslash, and the
// backslashes just before a quote (or the closing one) doubled. Elsewhere a
// backslash is literal, so paths keep theirs.
std::string quoteArgument(std::string_view argument)
{
    if (!argument.empty()
        && argument.find_first_of(" \t\n\v\"") == std::string_view::npos)
        return std::string(argument);

    auto quoted = std::string("\"");
    auto backslashes = 0;

    for (const auto c: argument)
    {
        if (c == '\\')
        {
            ++backslashes;
            continue;
        }

        if (c == '"')
            quoted.append(static_cast<size_t>(backslashes * 2 + 1), '\\');
        else
            quoted.append(static_cast<size_t>(backslashes), '\\');

        backslashes = 0;
        quoted += c;
    }

    quoted.append(static_cast<size_t>(backslashes * 2), '\\');
    return quoted + "\"";
}

} // namespace MakeASound::MSValidator
