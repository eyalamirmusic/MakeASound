// The VERSIONINFO makeasound_add_plugin gave the Windows fixtures in
// Tests/VersionInfo, read back through the Win32 version API, as an installer
// reads it. Each binary's path comes in as a MAKEASOUND_VERSION_INFO_* definition,
// empty when that format was not built. The expected identities are the ones
// Tests/VersionInfo/CMakeLists.txt declares: keep the two in step.

#include <NanoTest/NanoTest.h>

#include <windows.h>

#include <optional>
#include <string>
#include <string_view>

namespace VersionInfoTestsWindows
{
using namespace nano;

namespace
{
struct VersionInfo
{
    WORD fileVersion[4] {};
    WORD productVersion[4] {};
    std::wstring companyName;
    std::wstring productName;
    std::wstring fileDescription;
    std::wstring internalName;
    std::wstring originalFilename;
    std::wstring fileVersionText;
    std::wstring productVersionText;
};

std::wstring widen(std::string_view text)
{
    auto size = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    auto wide = std::wstring(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

std::wstring queryString(const std::string& block, const std::wstring& name)
{
    auto* value = static_cast<wchar_t*>(nullptr);
    auto length = UINT {};
    auto path = name;

    if (!VerQueryValueW(block.data(), path.c_str(), reinterpret_cast<void**>(&value),
                        &length)
        || value == nullptr || length == 0)
        return {};

    // The length counts the terminating null.
    return std::wstring(value, length - 1);
}

// The binary's VERSIONINFO, through GetFileVersionInfoW and VerQueryValueW, the
// strings from the first language the Translation table names; none without one.
std::optional<VersionInfo> readVersionInfo(const std::wstring& file)
{
    auto handle = DWORD {};
    auto size = GetFileVersionInfoSizeW(file.c_str(), &handle);

    if (size == 0)
        return std::nullopt;

    auto block = std::string(size, '\0');

    if (!GetFileVersionInfoW(file.c_str(), 0, size, block.data()))
        return std::nullopt;

    auto* fixed = static_cast<VS_FIXEDFILEINFO*>(nullptr);
    auto fixedLength = UINT {};

    if (!VerQueryValueW(block.data(), L"\\", reinterpret_cast<void**>(&fixed),
                        &fixedLength)
        || fixed == nullptr || fixedLength < sizeof(VS_FIXEDFILEINFO))
        return std::nullopt;

    struct Translation
    {
        WORD language;
        WORD codePage;
    };

    auto* translation = static_cast<Translation*>(nullptr);
    auto translationLength = UINT {};

    if (!VerQueryValueW(block.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<void**>(&translation), &translationLength)
        || translation == nullptr || translationLength < sizeof(Translation))
        return std::nullopt;

    wchar_t prefix[64] {};
    swprintf_s(prefix, L"\\StringFileInfo\\%04x%04x\\", translation->language,
               translation->codePage);

    auto info = VersionInfo {};
    info.fileVersion[0] = HIWORD(fixed->dwFileVersionMS);
    info.fileVersion[1] = LOWORD(fixed->dwFileVersionMS);
    info.fileVersion[2] = HIWORD(fixed->dwFileVersionLS);
    info.fileVersion[3] = LOWORD(fixed->dwFileVersionLS);
    info.productVersion[0] = HIWORD(fixed->dwProductVersionMS);
    info.productVersion[1] = LOWORD(fixed->dwProductVersionMS);
    info.productVersion[2] = HIWORD(fixed->dwProductVersionLS);
    info.productVersion[3] = LOWORD(fixed->dwProductVersionLS);

    auto string = [&](const wchar_t* name)
    { return queryString(block, std::wstring(prefix) + name); };

    info.companyName = string(L"CompanyName");
    info.productName = string(L"ProductName");
    info.fileDescription = string(L"FileDescription");
    info.internalName = string(L"InternalName");
    info.originalFilename = string(L"OriginalFilename");
    info.fileVersionText = string(L"FileVersion");
    info.productVersionText = string(L"ProductVersion");
    return info;
}

struct Expected
{
    std::wstring name;
    std::wstring company;
    std::wstring version;
    WORD numbers[4];
};

// The binary at PATH (UTF-8) carries EXPECTED, its OriginalFilename the name
// plus SUFFIX. An empty PATH is a format that was not built: nothing to check.
void checkBinary(std::string_view path,
                 const Expected& expected,
                 const std::wstring& suffix)
{
    if (path.empty())
        return;

    auto info = readVersionInfo(widen(path));
    check(info.has_value());

    if (!info)
        return;

    for (auto part = 0; part < 4; ++part)
    {
        check(info->fileVersion[part] == expected.numbers[part]);
        check(info->productVersion[part] == expected.numbers[part]);
    }

    check(info->companyName == expected.company);
    check(info->productName == expected.name);
    check(info->fileDescription == expected.name);
    check(info->internalName == expected.name);
    check(info->originalFilename == expected.name + suffix);
    check(info->fileVersionText == expected.version);
    check(info->productVersionText == expected.version);
}

// VersionInfoFixture: a two-number VERSION with a suffix, and a COMPANY with
// quotes, a backslash and non-ASCII letters.
const auto fixture = Expected {
    .name = L"VersionInfo Fixture",
    .company = L"\u00DCn\u00EFc\u00F8d\u00E9 \"Quoted\" Back\\slash Co",
    .version = L"2.5-beta1",
    .numbers = {2, 5, 0, 0}};

// VersionInfoFour: a four-number VERSION with a leading v, and a COMPANY with CJK
// and a character past U+FFFF, a surrogate pair in UTF-16.
const auto four = Expected {.name = L"VersionInfo Four",
                            .company = L"Beat \U0001F3B5 \u65E5\u672C Co",
                            .version = L"v1.2.3.4",
                            .numbers = {1, 2, 3, 4}};
} // namespace

auto tVST3 = test("VersionInfo/vst3") = []
{ checkBinary(MAKEASOUND_VERSION_INFO_VST3, fixture, L".vst3"); };

auto tAAX = test("VersionInfo/aax") = []
{ checkBinary(MAKEASOUND_VERSION_INFO_AAX, fixture, L".aaxplugin"); };

auto tCLAP = test("VersionInfo/clap") = []
{ checkBinary(MAKEASOUND_VERSION_INFO_CLAP, fixture, L".clap"); };

auto tFour = test("VersionInfo/fourNumbersAndSurrogates") = []
{ checkBinary(MAKEASOUND_VERSION_INFO_FOUR, four, L".vst3"); };

// The reader finds nothing where there is nothing: this test executable has no
// VERSIONINFO, so a pass above is the resource's, not the reader's invention.
auto tNone = test("VersionInfo/aBinaryWithoutOneHasNone") = []
{
    wchar_t self[MAX_PATH] {};
    check(GetModuleFileNameW(nullptr, self, MAX_PATH) > 0);
    check(!readVersionInfo(self).has_value());
};
} // namespace VersionInfoTestsWindows
