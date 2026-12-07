#include "CLAPFormat.h"
#include "../Scan/SearchFolders.h"

namespace MakeASound::Hosting
{

Vector<std::string> CLAPFormat::defaultSearchFolders() const
{
    auto folders = Vector<std::string>();
    SearchFolders::addSearchPath(folders, "CLAP_PATH", ':');
    SearchFolders::addBelowHome(folders, "Library/Audio/Plug-Ins/CLAP");
    SearchFolders::addIfPresent(folders, "/Library/Audio/Plug-Ins/CLAP");

    return folders;
}

} // namespace MakeASound::Hosting
