#pragma once

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/StdPath.h>

#include <filesystem>
#include <string_view>

namespace TestFiles
{

// An empty folder per case, <temp>/<suite>/<name>: ctest runs cases in parallel
// processes, so no two cases may share one.
inline std::filesystem::path freshFolder(std::string_view suite,
                                         std::string_view name)
{
    auto folder = eacp::FilePath::tempDirectory() / suite / name;
    eacp::Files::removeAll(folder);
    eacp::Files::createDirectories(folder);
    return eacp::toStdPath(folder);
}

} // namespace TestFiles
