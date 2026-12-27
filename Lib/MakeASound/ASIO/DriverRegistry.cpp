#include "DriverRegistry.h"

#include <eacp/Core/Utils/Strings.h>

#include <array>
#include <memory>
#include <type_traits>

namespace MakeASound::ASIO
{
namespace
{
constexpr auto maxKeyNameLength = 255;

struct KeyCloser
{
    void operator()(HKEY key) const noexcept { RegCloseKey(key); }
};

using UniqueKey = std::unique_ptr<std::remove_pointer_t<HKEY>, KeyCloser>;

UniqueKey openForReading(HKEY root, const std::wstring& path) noexcept
{
    auto key = HKEY {};
    auto access = KEY_READ | KEY_WOW64_64KEY;

    if (RegOpenKeyExW(root, path.c_str(), 0, access, &key) != ERROR_SUCCESS)
        return {};

    return UniqueKey {key};
}

std::string readString(HKEY key, const wchar_t* subKey, const wchar_t* valueName)
{
    auto numBytes = DWORD {};

    if (RegGetValueW(
            key, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &numBytes)
        != ERROR_SUCCESS)
        return {};

    auto text = std::wstring(numBytes / sizeof(wchar_t), L'\0');

    if (RegGetValueW(
            key, subKey, valueName, RRF_RT_REG_SZ, nullptr, text.data(), &numBytes)
        != ERROR_SUCCESS)
        return {};

    return eacp::Strings::narrow(text.c_str());
}

bool isHexDigit(char character) noexcept
{
    return (character >= '0' && character <= '9')
           || (character >= 'a' && character <= 'f')
           || (character >= 'A' && character <= 'F');
}

bool isClassId(std::string_view text) noexcept
{
    static constexpr auto pattern =
        std::string_view {"{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}"};

    if (text.size() != pattern.size())
        return false;

    for (auto i = std::size_t {}; i < pattern.size(); ++i)
    {
        auto matches =
            pattern[i] == 'x' ? isHexDigit(text[i]) : text[i] == pattern[i];

        if (!matches)
            return false;
    }

    return true;
}
} // namespace

std::optional<DriverEntry> makeDriverEntry(std::string_view name,
                                           std::string_view classId,
                                           std::string_view description)
{
    if (name.empty() || !isClassId(classId))
        return std::nullopt;

    auto shownDescription = description.empty() ? name : description;

    return DriverEntry {.name = std::string {name},
                        .classId = std::string {classId},
                        .description = std::string {shownDescription}};
}

Vector<DriverEntry> getInstalledDrivers()
{
    return getDriversRegisteredUnder(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO");
}

Vector<DriverEntry> getDriversRegisteredUnder(HKEY root, const std::wstring& path)
{
    auto drivers = Vector<DriverEntry> {};
    auto key = openForReading(root, path);

    if (key == nullptr)
        return drivers;

    for (auto index = DWORD {};; ++index)
    {
        auto name = std::array<wchar_t, maxKeyNameLength + 1> {};
        auto length = static_cast<DWORD>(name.size());

        if (RegEnumKeyExW(key.get(),
                          index,
                          name.data(),
                          &length,
                          nullptr,
                          nullptr,
                          nullptr,
                          nullptr)
            != ERROR_SUCCESS)
            return drivers;

        if (auto entry =
                makeDriverEntry(eacp::Strings::narrow(name.data()),
                                readString(key.get(), name.data(), L"CLSID"),
                                readString(key.get(), name.data(), L"Description")))
            drivers.add(*entry);
    }
}

} // namespace MakeASound::ASIO
