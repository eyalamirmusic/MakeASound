#include "DeviceEvents.h"

namespace MakeASound
{

OwningPointer<DeviceEvents> watchDeviceEvents(const std::function<void()>&)
{
    return {};
}

} // namespace MakeASound
