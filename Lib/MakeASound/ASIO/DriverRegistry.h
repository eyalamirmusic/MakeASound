#pragma once

#include <eacp/Core/Utils/WinInclude.h>

#include "../Common/Common.h"

#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::ASIO
{

struct DriverEntry
{
    std::string name;

    // "{8-4-4-4-12}", in hex digits.
    std::string classId;

    // The name, where the driver registered no description.
    std::string description;
};

// Nothing for an entry with no name or a malformed class id.
std::optional<DriverEntry> makeDriverEntry(std::string_view name,
                                           std::string_view classId,
                                           std::string_view description);

// Reads the registry alone, from any thread: no driver is loaded.
Vector<DriverEntry> getInstalledDrivers();

// One entry per subkey of `path`, malformed ones skipped.
Vector<DriverEntry> getDriversRegisteredUnder(HKEY root, const std::wstring& path);

} // namespace MakeASound::ASIO
