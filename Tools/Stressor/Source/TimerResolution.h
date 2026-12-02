#pragma once

namespace MakeASound::Stressor
{

struct ScopedTimerResolution
{
    ScopedTimerResolution();
    ~ScopedTimerResolution();

    ScopedTimerResolution(const ScopedTimerResolution&) = delete;
    ScopedTimerResolution& operator=(const ScopedTimerResolution&) = delete;
};

} // namespace MakeASound::Stressor
