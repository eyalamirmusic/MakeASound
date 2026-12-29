#pragma once

#include "../Common/Common.h"

#include <functional>

namespace MakeASound
{

// shouldResume is only set on an ending.
using InterruptionHandler = std::function<void(bool began, bool shouldResume)>;

// The handler runs on the platform's posting thread; destruction removes it first.
class InterruptionWatcher
{
public:
    virtual ~InterruptionWatcher() = default;
};

// Only iOS's session is interrupted: elsewhere this returns null.
OwningPointer<InterruptionWatcher>
    watchInterruptions(const InterruptionHandler& handler);

} // namespace MakeASound
