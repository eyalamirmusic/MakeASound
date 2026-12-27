#pragma once

#include "DriverCapabilities.h"
#include "DriverRegistry.h"
#include "DriverThread.h"

#include <wrl/client.h>

#include <functional>
#include <memory>
#include <type_traits>

namespace MakeASound::ASIO
{

// Hands over one reference, as CoCreateInstance does. Called on the driver thread.
using DriverFactory = std::function<HRESULT(const CLSID& classId, IASIO** driver)>;

HRESULT createInstalledDriver(const CLSID& classId, IASIO** driver) noexcept;

// Holds at most one driver. Any thread may call it, and waits for the driver thread.
class DriverHost
{
public:
    explicit DriverHost(DriverFactory factoryToUse = createInstalledDriver);
    ~DriverHost();

    DriverHost(const DriverHost&) = delete;
    DriverHost& operator=(const DriverHost&) = delete;

    // Releases the driver held before; after a failure none is held.
    DriverStatus load(const DriverEntry& entry);
    void unload();
    bool isLoaded() const;

    // INVALID_USE with no driver loaded.
    CapabilitiesResult getCapabilities();

    // Runs `work`, which must not throw, on the driver thread and returns its
    // answer; INVALID_USE, without running it, with no driver loaded.
    Error withDriver(const std::function<Error(IASIO& driver)>& work);

private:
    struct WindowDestroyer
    {
        void operator()(HWND window) const noexcept { DestroyWindow(window); }
    };

    using UniqueWindow =
        std::unique_ptr<std::remove_pointer_t<HWND>, WindowDestroyer>;

    DriverStatus loadOnDriverThread(const DriverEntry& entry);
    HWND getOwnerWindow() noexcept;

    DriverFactory factory;

    // Only the driver thread touches these.
    UniqueWindow ownerWindow;
    Microsoft::WRL::ComPtr<IASIO> driver;

    mutable DriverThread thread;
};

} // namespace MakeASound::ASIO
