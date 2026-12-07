#include "SearchFolders.h"
#include "../PathText.h"

#include <eacp/Core/Utils/Environment.h>
#include <eacp/Core/Utils/Strings.h>

namespace MakeASound::Hosting::SearchFolders
{

namespace
{
std::filesystem::path expanded(std::string_view entry, const std::string& home)
{
    if (entry != "~" && !entry.starts_with("~/"))
        return stdPath(entry);

    if (home.empty())
        return {};

    return stdPath(home + std::string(entry.substr(1)));
}
} // namespace

void addIfPresent(Vector<std::string>& folders, const std::filesystem::path& folder)
{
    auto normal = folder.lexically_normal();

    if (normal.has_relative_path() && !normal.has_filename())
        normal = normal.parent_path();

    auto ec = std::error_code();

    if (!normal.empty() && std::filesystem::is_directory(normal, ec))
        folders.addIfNotThere(pathText(normal));
}

void addSearchPath(Vector<std::string>& folders,
                   const char* variable,
                   char separator,
                   bool expandHome)
{
    const auto home = expandHome ? eacp::getEnvValue("HOME") : std::string();

    for (const auto& entry:
         eacp::Strings::split(eacp::getEnvValue(variable), separator))
    {
        if (entry.empty())
            continue;

        addIfPresent(folders, expandHome ? expanded(entry, home) : stdPath(entry));
    }
}

void addBelow(Vector<std::string>& folders,
              const char* variable,
              std::string_view below)
{
    const auto root = eacp::getEnv(variable);

    if (root && !root->empty())
        addIfPresent(folders, stdPath(*root) / stdPath(below));
}

void addBelowHome(Vector<std::string>& folders, std::string_view below)
{
    addBelow(folders, "HOME", below);
}

} // namespace MakeASound::Hosting::SearchFolders
