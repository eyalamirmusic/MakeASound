#include "TimerResolution.h"

#include <windows.h>
#include <timeapi.h>

namespace MakeASound::Stressor
{

ScopedTimerResolution::ScopedTimerResolution()
{
    timeBeginPeriod(1);
}

ScopedTimerResolution::~ScopedTimerResolution()
{
    timeEndPeriod(1);
}

} // namespace MakeASound::Stressor
