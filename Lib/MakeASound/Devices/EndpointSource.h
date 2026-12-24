#pragma once

#include "../Common/Common.h"
#include "DeviceInfo.h"

#include <functional>

namespace MakeASound
{

// Internal: what DeviceWatcher watches. Every call comes from one thread.
class EndpointSource
{
public:
    virtual ~EndpointSource() = default;

    // onEvent may be called from any thread, and once more after destruction. False
    // where there are no events.
    virtual bool watch(const std::function<void()>& onEvent) = 0;

    virtual Error read(Vector<EndpointInfo>& endpoints) = 0;
};

OwningPointer<EndpointSource> makeEndpointSource(Backend backend);

} // namespace MakeASound
