#include "SearchFolders.h"
#include "../PathText.h"

#include <eacp/Core/Utils/Environment.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Strings.h>

namespace MakeASound::Hosting::SearchFolders
{

namespace
{
FilePath expanded(std::string_view entry, const std::string& home)
{
    if (entry != "~" && !entry.starts_with("~/"))
        return FilePath::fromNative(entry);

    if (home.empty())
        return {};

    return FilePath::fromNative(home + std::string(entry.substr(1)));
}

// lexicallyNormal() keeps one trailing separator ("a/b/"). Drop it unless it is
// the root's own ("/", "C:/"), as std::filesystem's has_relative_path() &&
// !has_filename() decided.
FilePath withoutTrailingSlash(const FilePath& path)
{
    const auto& text = path.str();
    const auto isRoot =
        text == "/" || text == "//" || (text.size() == 3 && text[1] == ':');

    if (!text.ends_with('/') || isRoot)
        return path;

    return FilePath(text.substr(0, text.size() - 1));
}
} // namespace

void addIfPresent(Vector<std::string>& folders, const FilePath& folder)
{
    const auto normal = withoutTrailingSlash(folder.lexicallyNormal());

    if (!normal.empty() && eacp::Files::isDirectory(normal))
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

        addIfPresent(folders,
                     expandHome ? expanded(entry, home)
                                : FilePath::fromNative(entry));
    }
}

void addBelow(Vector<std::string>& folders,
              const char* variable,
              std::string_view below)
{
    const auto root = eacp::getEnv(variable);

    if (root && !root->empty())
        addIfPresent(folders, FilePath::fromNative(*root) / below);
}

void addBelowHome(Vector<std::string>& folders, std::string_view below)
{
    addBelow(folders, "HOME", below);
}

} // namespace MakeASound::Hosting::SearchFolders
