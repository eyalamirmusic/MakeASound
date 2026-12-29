#include "VST3Format.h"
#include "../Scan/SearchFolders.h"

namespace MakeASound::Hosting
{

Vector<std::string> VST3Format::defaultSearchFolders() const
{
    auto folders = Vector<std::string>();

    // JUCE's convention, ahead of the defaults.
    SearchFolders::addSearchPath(folders, "VST3_PATH", ':', true);
    SearchFolders::addBelowHome(folders, ".vst3");

    // The spec's order, as the SDK's Module::getModulePaths() walks them.
    SearchFolders::addIfPresent(folders, "/usr/lib64/vst3");
    SearchFolders::addIfPresent(folders, "/usr/lib/vst3");
    SearchFolders::addIfPresent(folders, "/usr/local/lib64/vst3");
    SearchFolders::addIfPresent(folders, "/usr/local/lib/vst3");

    return folders;
}

} // namespace MakeASound::Hosting
