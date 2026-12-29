// The folder helpers every format's default search folders are built from.

#include <MakeASound/Hosting/Scan/SearchFolders.h>

#include "ScopedVariable.h"
#include "TestFiles.h"

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>

#include <NanoTest/NanoTest.h>

#include <string>

namespace HostingSearchFoldersTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;

namespace
{
using eacp::FilePath;
using TestEnvironment::ScopedVariable;

constexpr auto variable = "MAKEASOUND_TEST_SEARCH_PATH";

FilePath freshFolder(const char* name)
{
    return TestFiles::freshFolder("MakeASoundHostingSearchFolders", name);
}

std::string text(const FilePath& path)
{
    return path.str();
}

auto tNormal = test("HostingSearchFolders/addIfPresentNormalises") = []
{
    const auto root = freshFolder("normal");
    eacp::Files::createDirectories(root / "Plugins");

    auto folders = Vector<std::string>();
    SearchFolders::addIfPresent(folders, root / "Plugins" / "");
    SearchFolders::addIfPresent(folders, root / "." / "x" / ".." / "Plugins");
    SearchFolders::addIfPresent(folders, root / "Missing");
    SearchFolders::addIfPresent(folders, FilePath());

    check(folders.size() == 1);
    check(folders.size() == 1 && folders[0] == text(root / "Plugins"));

    eacp::Files::removeAll(root);
};

auto tPath = test("HostingSearchFolders/searchPathKeepsOrder") = []
{
    const auto root = freshFolder("path");
    eacp::Files::createDirectories(root / "A");
    eacp::Files::createDirectories(root / "B");

    const auto a = text(root / "A");
    const auto b = text(root / "B");

    {
        const auto path = ScopedVariable(
            variable, b + ";;" + text(root / "Missing") + ";" + a + "/;" + b);
        auto folders = Vector<std::string>();
        SearchFolders::addSearchPath(folders, variable, ';');

        check(folders.size() == 2);
        check(folders.size() == 2 && folders[0] == b && folders[1] == a);
    }

    eacp::Files::removeAll(root);
};

auto tTilde = test("HostingSearchFolders/tildeIsHomeOnlyWhenAsked") = []
{
    const auto root = freshFolder("tilde");
    eacp::Files::createDirectories(root / "A");

    const auto home = ScopedVariable("HOME", text(root));
    const auto path = ScopedVariable(variable, "~/A;~;~nobody");

    auto plain = Vector<std::string>();
    SearchFolders::addSearchPath(plain, variable, ';');
    check(plain.empty());

    auto expanded = Vector<std::string>();
    SearchFolders::addSearchPath(expanded, variable, ';', true);

    check(expanded.size() == 2);
    check(expanded.size() == 2 && expanded[0] == text(root / "A")
          && expanded[1] == text(root));

    eacp::Files::removeAll(root);
};

auto tBelow = test("HostingSearchFolders/belowAVariableUsesForwardSlashes") = []
{
    const auto root = freshFolder("below");
    eacp::Files::createDirectories(root / "Programs" / "Common" / "VST3");

    auto folders = Vector<std::string>();

    {
        const auto unset = ScopedVariable(variable, "");
        SearchFolders::addBelow(folders, variable, "Programs/Common/VST3");
        check(folders.empty());
    }

    {
        // Native separators, as Windows spells its own variables.
        const auto set =
            ScopedVariable(variable, root.nativeString());
        SearchFolders::addBelow(folders, variable, "Programs/Common/VST3");
    }

    {
        const auto home = ScopedVariable("HOME", text(root));
        SearchFolders::addBelowHome(folders, "Programs/Common/VST3");
        SearchFolders::addBelowHome(folders, "Missing");
    }

    check(folders.size() == 1);
    check(folders.size() == 1
          && folders[0] == text(root / "Programs" / "Common" / "VST3"));

    eacp::Files::removeAll(root);
};
} // namespace
} // namespace HostingSearchFoldersTests
