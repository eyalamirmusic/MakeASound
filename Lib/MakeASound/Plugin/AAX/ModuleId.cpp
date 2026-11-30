// Compiled into each <Name>-AAX module by makeasound_add_plugin, the one entry
// TU that differs per module: the shared EntryPoint.cpp is compiled once.
#include "ModuleId.h"

std::string_view MakeASound::AAX::moduleBundleId() noexcept
{
    return MAKEASOUND_AAX_BUNDLE_ID;
}

std::string_view MakeASound::AAX::modulePackageName() noexcept
{
    return MAKEASOUND_AAX_PACKAGE_NAME;
}
