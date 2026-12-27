#include "ASIO-Backend.h"

#include <eacp/Core/Utils/Strings.h>

namespace MakeASound::ASIO
{

Error getError(ASIOError result) noexcept
{
    switch (result)
    {
        case ASE_OK:
        case ASE_SUCCESS:
            return Error::NoError;

        case ASE_NotPresent:
            return Error::INVALID_DEVICE;

        case ASE_InvalidParameter:
            return Error::INVALID_PARAMETER;

        case ASE_InvalidMode:
        case ASE_SPNotAdvancing:
            return Error::INVALID_USE;

        case ASE_HWMalfunction:
        case ASE_NoClock:
            return Error::DRIVER_ERROR;

        case ASE_NoMemory:
            return Error::MEMORY_ERROR;

        default:
            return Error::UNKNOWN_ERROR;
    }
}

Error getLoadError(HRESULT result) noexcept
{
    if (SUCCEEDED(result))
        return Error::NoError;

    switch (result)
    {
        case REGDB_E_CLASSNOTREG:
            return Error::INVALID_DEVICE;

        case E_OUTOFMEMORY:
            return Error::MEMORY_ERROR;

        case CO_E_NOTINITIALIZED:
            return Error::THREAD_ERROR;

        default:
            return Error::DRIVER_ERROR;
    }
}

std::string fromDriverText(const char* text)
{
    static constexpr auto untilTerminator = -1;

    auto sizeWithTerminator =
        MultiByteToWideChar(CP_ACP, 0, text, untilTerminator, nullptr, 0);

    if (sizeWithTerminator <= 1)
        return {};

    auto wide = std::wstring(static_cast<std::size_t>(sizeWithTerminator), L'\0');
    MultiByteToWideChar(
        CP_ACP, 0, text, untilTerminator, wide.data(), sizeWithTerminator);
    wide.pop_back();

    return eacp::Strings::narrow(wide);
}

} // namespace MakeASound::ASIO
