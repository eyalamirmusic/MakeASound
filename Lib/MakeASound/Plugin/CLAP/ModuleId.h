#pragma once

#include <string_view>

namespace MakeASound::CLAP
{
// The bundle id makeasound_add_plugin gave this module (MAKEASOUND_CLAP_BUNDLE_ID),
// defined by the module's ModuleId.cpp, or by a test binary of its own.
std::string_view moduleBundleId() noexcept;
} // namespace MakeASound::CLAP
