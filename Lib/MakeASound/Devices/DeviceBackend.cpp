#include "DeviceBackend.h"
#include "DeviceQueries.h"
#include "../MiniAudio/MiniAudioDeviceManager.h"

namespace MakeASound
{

Vector<int> DeviceBackend::getBlockSizes(const DeviceInfo& device)
{
    return getSupportedBlockSizes(device);
}

EA::OwnedVector<DeviceBackend> makeDeviceBackends()
{
    auto backends = EA::OwnedVector<DeviceBackend> {};
    addExtraBackends(backends);
    backends.createDerived<MiniAudio::DeviceManager>();
    return backends;
}

} // namespace MakeASound
