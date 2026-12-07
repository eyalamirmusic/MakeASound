// The Linux VST3 default folders: VST3_PATH's entries first, as JUCE has them.

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include "ScopedVariable.h"

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>

#include <string>

namespace HostingVST3FoldersTests
{
using namespace nano;
using namespace MakeASound::Hosting;

namespace
{
using eacp::FilePath;
using TestEnvironment::ScopedVariable;

auto tPath = test("HostingVST3Scan/vst3PathComesFirstOnLinux") = []
{
    const auto root = FilePath::tempDirectory() / "MakeASoundHostingVST3Folders";
    eacp::Files::removeAll(root);
    eacp::Files::createDirectories(root / "First");
    eacp::Files::createDirectories(root / "Second");

    const auto first = (root / "First").str();
    const auto second = (root / "Second").str();
    const auto missing = (root / "Missing").str();

    {
        const auto variable = ScopedVariable(
            "VST3_PATH", first + "::" + missing + ":" + second + "/:" + first);
        const auto folders = VST3Format().defaultSearchFolders();

        check(folders.size() >= 2);
        check(folders[0] == first);
        check(folders[1] == second);
        check(!folders.contains(missing));

        auto count = 0;

        for (const auto& folder: folders)
            count += folder == first ? 1 : 0;

        check(count == 1);
    }

    eacp::Files::removeAll(root);
};

auto tHome = test("HostingVST3Scan/vst3PathReadsALeadingTildeAsHome") = []
{
    const auto root = FilePath::tempDirectory() / "MakeASoundHostingVST3FoldersHome";
    eacp::Files::removeAll(root);
    eacp::Files::createDirectories(root / "Plugins");
    eacp::Files::createDirectories(root / ".vst3");

    const auto plugins = (root / "Plugins").str();
    const auto user = (root / ".vst3").str();

    {
        const auto home = ScopedVariable("HOME", root.str());
        const auto variable =
            ScopedVariable("VST3_PATH", "~/Plugins:~/.vst3/:~nobody:~");
        const auto folders = VST3Format().defaultSearchFolders();

        check(folders.size() >= 3);
        check(folders[0] == plugins);
        check(folders[1] == user);
        check(folders[2] == root.str());

        auto count = 0;

        for (const auto& folder: folders)
        {
            count += folder == user ? 1 : 0;
            check(folder.find('~') == std::string::npos);
        }

        check(count == 1);
    }

    eacp::Files::removeAll(root);
};
} // namespace
} // namespace HostingVST3FoldersTests
