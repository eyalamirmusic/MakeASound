#include "EndpointSource.h"
#include "DeviceEvents.h"
#include "../MiniAudio/MiniAudioDeviceManager.h"

namespace MakeASound
{

namespace
{
class BackendEndpointSource final : public EndpointSource
{
public:
    explicit BackendEndpointSource(Backend backend)
    {
        if (backend != Backend::Unknown)
            devices.setBackend(backend);
    }

    bool watch(const std::function<void()>& onEvent) override
    {
        events = watchDeviceEvents(onEvent);

        return events != nullptr;
    }

    Error read(Vector<EndpointInfo>& endpoints) override
    {
        if (events != nullptr)
            events->followDevices();

        return devices.readEndpoints(endpoints);
    }

private:
    MiniAudio::DeviceManager devices;
    OwningPointer<DeviceEvents> events;
};
} // namespace

OwningPointer<EndpointSource> makeEndpointSource(Backend backend)
{
    return EA::makeOwned<BackendEndpointSource>(backend);
}

} // namespace MakeASound
