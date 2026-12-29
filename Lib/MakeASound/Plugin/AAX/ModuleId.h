#pragma once

#include <string_view>

namespace MakeASound::AAX
{
// The bundle id the binary ships under, which every effect id derives from.
// Defined once per binary: by ModuleId.cpp from MAKEASOUND_AAX_BUNDLE_ID in a
// module, by the tests in theirs.
std::string_view moduleBundleId() noexcept;

// The bundle's name (MAKEASOUND_AAX_PACKAGE_NAME), by the module's ModuleId.cpp.
std::string_view modulePackageName() noexcept;
} // namespace MakeASound::AAX
