#include "DeviceEvents.h"

#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <atomic>

namespace MakeASound
{

namespace
{
using Microsoft::WRL::ComPtr;

class ComApartment
{
public:
    ComApartment() noexcept
        : owned(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
    }

    ~ComApartment()
    {
        if (owned)
            CoUninitialize();
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

private:
    bool owned;
};

// Refcounted, so a call that outlives the unregistration still finds onEvent.
class NotificationClient final : public IMMNotificationClient
{
public:
    explicit NotificationClient(const std::function<void()>& onEventToUse)
        : onEvent(onEventToUse)
    {
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        auto left = --references;

        if (left == 0)
            delete this;

        return left;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
    {
        if (object == nullptr)
            return E_POINTER;

        *object = nullptr;

        if (id != __uuidof(IUnknown) && id != __uuidof(IMMNotificationClient))
            return E_NOINTERFACE;

        *object = static_cast<IMMNotificationClient*>(this);
        AddRef();

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override
    {
        return notify();
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return notify(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return notify(); }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow,
                                                     ERole,
                                                     LPCWSTR) override
    {
        return notify();
    }

    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,
                                                     const PROPERTYKEY) override
    {
        return S_OK;
    }

private:
    ~NotificationClient() = default;

    HRESULT notify()
    {
        onEvent();
        return S_OK;
    }

    std::atomic<ULONG> references {1};
    std::function<void()> onEvent;
};

class MMDeviceEvents final : public DeviceEvents
{
public:
    explicit MMDeviceEvents(const std::function<void()>& onEvent)
    {
        client.Attach(new NotificationClient(onEvent));

        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                    nullptr,
                                    CLSCTX_ALL,
                                    IID_PPV_ARGS(&enumerator))))
            return;

        listening = SUCCEEDED(
            enumerator->RegisterEndpointNotificationCallback(client.Get()));
    }

    ~MMDeviceEvents() override
    {
        if (listening)
            enumerator->UnregisterEndpointNotificationCallback(client.Get());
    }

    bool isListening() const { return listening; }

private:
    ComApartment apartment;
    ComPtr<NotificationClient> client;
    ComPtr<IMMDeviceEnumerator> enumerator;
    bool listening = false;
};
} // namespace

OwningPointer<DeviceEvents> watchDeviceEvents(const std::function<void()>& onEvent)
{
    auto events = EA::makeOwned<MMDeviceEvents>(onEvent);

    if (!events->isListening())
        return {};

    return events;
}

} // namespace MakeASound
