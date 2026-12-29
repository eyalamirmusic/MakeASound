#include "CLAPFormat.h"
#include "../Scan/SearchFolders.h"

namespace MakeASound::Hosting
{

Vector<std::string> CLAPFormat::defaultSearchFolders() const
{
    auto folders = Vector<std::string>();
    SearchFolders::addSearchPath(folders, "CLAP_PATH", ';');
    SearchFolders::addBelow(folders, "COMMONPROGRAMFILES", "CLAP");
    SearchFolders::addBelow(folders, "LOCALAPPDATA", "Programs/Common/CLAP");

    return folders;
}

} // namespace MakeASound::Hosting
