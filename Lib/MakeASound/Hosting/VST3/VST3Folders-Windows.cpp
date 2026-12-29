#include "VST3Format.h"
#include "../Scan/SearchFolders.h"

namespace MakeASound::Hosting
{

Vector<std::string> VST3Format::defaultSearchFolders() const
{
    auto folders = Vector<std::string>();
    SearchFolders::addBelow(folders, "COMMONPROGRAMFILES", "VST3");
    SearchFolders::addBelow(folders, "LOCALAPPDATA", "Programs/Common/VST3");

    return folders;
}

} // namespace MakeASound::Hosting
