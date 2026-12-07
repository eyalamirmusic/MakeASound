#include "VST3Format.h"
#include "../Scan/SearchFolders.h"

namespace MakeASound::Hosting
{

Vector<std::string> VST3Format::defaultSearchFolders() const
{
    auto folders = Vector<std::string>();
    SearchFolders::addBelowHome(folders, "Library/Audio/Plug-Ins/VST3");
    SearchFolders::addIfPresent(folders, "/Library/Audio/Plug-Ins/VST3");

    return folders;
}

} // namespace MakeASound::Hosting
