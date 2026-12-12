#include "SessionInterruptions.h"

namespace MakeASound
{

OwningPointer<InterruptionWatcher> watchInterruptions(const InterruptionHandler&)
{
    return {};
}

} // namespace MakeASound
