// The folder helpers every format's default search folders are built from.

#include <MakeASound/Hosting/Scan/SearchFolders.h>

#include "ScopedVariable.h"
#include "TestFiles.h"

#include <eacp/Core/Utils/FilePath.h>

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>

namespace HostingSearchFoldersTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;

namespace
{
namespace fs = std::filesystem;

using TestEnvironment::ScopedVariable;

constexpr auto variable = "MAKEASOUND_TEST_SEARCH_PATH";

fs::path freshFolder(const char* name)
{
    return TestFiles::freshFolder("MakeASoundHostingSearchFolders", name);
}

std::string text(const fs::path& path)
{
    return eacp::FilePath(path).str();
}

auto tNormal = test("HostingSearchFolders/addIfPresentNormalises") = []
{
    const auto root = freshFolder("normal");
    fs::create_directories(root / "Plugins");

    auto folders = Vector<std::string>();
    SearchFolders::addIfPresent(folders, root / "Plugins" / "");
    SearchFolders::addIfPresent(folders, root / "." / "x" / ".." / "Plugins");
    SearchFolders::addIfPresent(folders, root / "Missing");
    SearchFolders::addIfPresent(folders, fs::path());

    check(folders.size() == 1);
    check(folders.size() == 1 && folders[0] == text(root / "Plugins"));

    fs::remove_all(root);
};

auto tPath = test("HostingSearchFolders/searchPathKeepsOrder") = []
{
    const auto root = freshFolder("path");
    fs::create_directories(root / "A");
    fs::create_directories(root / "B");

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

    fs::remove_all(root);
};

auto tTilde = test("HostingSearchFolders/tildeIsHomeOnlyWhenAsked") = []
{
    const auto root = freshFolder("tilde");
    fs::create_directories(root / "A");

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

    fs::remove_all(root);
};

auto tBelow = test("HostingSearchFolders/belowAVariableUsesForwardSlashes") = []
{
    const auto root = freshFolder("below");
    fs::create_directories(root / "Programs" / "Common" / "VST3");

    auto folders = Vector<std::string>();

    {
        const auto unset = ScopedVariable(variable, "");
        SearchFolders::addBelow(folders, variable, "Programs/Common/VST3");
        check(folders.empty());
    }

    {
        // Native separators, as Windows spells its own variables.
        const auto set =
            ScopedVariable(variable, eacp::FilePath(root).nativeString());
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

    fs::remove_all(root);
};
} // namespace
} // namespace HostingSearchFoldersTests
