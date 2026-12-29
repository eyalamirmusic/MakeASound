#include "ASIODeviceManager.h"

namespace MakeASound
{

void addExtraBackends(EA::OwnedVector<DeviceBackend>& backends)
{
    backends.createDerived<ASIO::DeviceManager>();
}

} // namespace MakeASound
