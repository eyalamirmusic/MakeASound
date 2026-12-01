#include "CLAPFolders.h"
#include "../PathText.h"

#include <eacp/Core/Utils/Environment.h>
#include <eacp/Core/Utils/Strings.h>

namespace MakeASound::Hosting::CLAPFolders
{

void addIfPresent(Vector<std::string>& folders, const std::filesystem::path& folder)
{
    auto normal = folder.lexically_normal();

    if (normal.has_relative_path() && !normal.has_filename())
        normal = normal.parent_path();

    auto ec = std::error_code();

    if (!normal.empty() && std::filesystem::is_directory(normal, ec))
        folders.addIfNotThere(pathText(normal));
}

void addSearchPath(Vector<std::string>& folders, char separator)
{
    for (const auto& entry:
         eacp::Strings::split(eacp::getEnvValue("CLAP_PATH"), separator))
        if (!entry.empty())
            addIfPresent(folders, stdPath(entry));
}

} // namespace MakeASound::Hosting::CLAPFolders
