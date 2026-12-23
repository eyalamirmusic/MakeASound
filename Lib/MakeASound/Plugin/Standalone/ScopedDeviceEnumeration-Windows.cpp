#include "ScopedDeviceEnumeration.h"

#include <windows.h>
#include <objbase.h>

namespace MakeASound::Standalone
{

ScopedDeviceEnumeration::ScopedDeviceEnumeration() noexcept
    : ownsApartment(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
{
}

ScopedDeviceEnumeration::~ScopedDeviceEnumeration()
{
    if (ownsApartment)
        CoUninitialize();
}

} // namespace MakeASound::Standalone
