#include "DriverHost.h"

#include <eacp/Core/Utils/Strings.h>

#include <objbase.h>

#include <utility>

namespace MakeASound::ASIO
{

HRESULT createInstalledDriver(const CLSID& classId, IASIO** driver) noexcept
{
    return CoCreateInstance(classId,
                            nullptr,
                            CLSCTX_INPROC_SERVER,
                            classId,
                            reinterpret_cast<void**>(driver));
}

DriverHost::DriverHost(DriverFactory factoryToUse)
    : factory(std::move(factoryToUse))
{
}

DriverHost::~DriverHost()
{
    if (thread.isRunning())
        thread.run(
            [this]
            {
                driver.Reset();
                ownerWindow.reset();
            });
}

DriverStatus DriverHost::load(const DriverEntry& entry)
{
    auto status = DriverStatus {};
    auto error = thread.run([&] { status = loadOnDriverThread(entry); });

    if (error != Error::NoError)
        status.error = error;

    return status;
}

void DriverHost::unload()
{
    if (thread.isRunning())
        thread.run([this] { driver.Reset(); });
}

bool DriverHost::isLoaded() const
{
    auto loaded = false;

    if (thread.isRunning())
        thread.run([&] { loaded = driver != nullptr; });

    return loaded;
}

CapabilitiesResult DriverHost::getCapabilities()
{
    auto result = CapabilitiesResult {};
    auto error = withDriver(
        [&](IASIO& loaded)
        {
            result = readCapabilities(loaded);
            return result.status.error;
        });

    result.status.error = error;
    return result;
}

Error DriverHost::withDriver(const std::function<Error(IASIO& driver)>& work)
{
    auto error = Error::INVALID_USE;

    if (thread.isRunning())
        thread.run(
            [&]
            {
                if (driver != nullptr)
                    error = work(*driver.Get());
            });

    return error;
}

DriverStatus DriverHost::loadOnDriverThread(const DriverEntry& entry)
{
    driver.Reset();

    auto classId = CLSID {};

    if (FAILED(IIDFromString(eacp::Strings::widen(entry.classId).c_str(), &classId)))
        return {.error = Error::INVALID_PARAMETER};

    auto created = Microsoft::WRL::ComPtr<IASIO> {};
    auto result = factory(classId, created.GetAddressOf());

    if (FAILED(result))
        return {.error = getLoadError(result)};

    if (created == nullptr)
        return {.error = Error::DRIVER_ERROR};

    if (created->init(getOwnerWindow()) == ASIOFalse)
        return {.error = Error::DRIVER_ERROR,
                .message = getDriverErrorMessage(*created.Get())};

    driver = std::move(created);
    return {};
}

HWND DriverHost::getOwnerWindow() noexcept
{
    if (ownerWindow == nullptr)
        ownerWindow.reset(CreateWindowExW(0,
                                          L"STATIC",
                                          L"",
                                          WS_POPUP,
                                          0,
                                          0,
                                          0,
                                          0,
                                          nullptr,
                                          nullptr,
                                          GetModuleHandleW(nullptr),
                                          nullptr));

    return ownerWindow.get();
}

} // namespace MakeASound::ASIO
