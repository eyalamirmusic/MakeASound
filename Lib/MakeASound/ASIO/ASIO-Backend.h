#pragma once

#include <eacp/Core/Utils/WinInclude.h>

// The SDK header has no include guard: include it only through this one.
#include <iasiodrv.h>

#include "../Devices/DeviceInfo.h"

#include <string>

namespace MakeASound::ASIO
{

Error getError(ASIOError result) noexcept;

// For what CoCreateInstance returns. HRESULT and ASIOError are the same type.
Error getLoadError(HRESULT result) noexcept;

// UTF-8 from the system code page that drivers write in.
std::string fromDriverText(const char* text);

} // namespace MakeASound::ASIO
