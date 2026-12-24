#include "DeviceQueries.h"

namespace MakeASound
{

Vector<int> getSupportedBlockSizes(const DeviceInfo& /*device*/)
{
    auto sizes = Vector<int>();

    for (auto size = 64; size <= 2048; size *= 2)
        sizes.add(size);

    return sizes;
}

int getRouteLatency(const DeviceInfo& /*device*/, bool /*input*/)
{
    return 0;
}

std::string getDefaultDeviceName(bool /*input*/)
{
    return {};
}

int getCurrentSampleRate(const DeviceInfo& /*device*/)
{
    return 0;
}

int getCurrentSampleRate(const EndpointId& /*endpoint*/)
{
    return 0;
}

} // namespace MakeASound
