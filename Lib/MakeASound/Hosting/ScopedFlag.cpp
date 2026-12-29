#include "ScopedFlag.h"

namespace MakeASound::Hosting
{

ScopedFlag::ScopedFlag(std::atomic<bool>& flagToUse) noexcept
    : flag(flagToUse)
{
    flag.store(true, std::memory_order_seq_cst);
}

ScopedFlag::~ScopedFlag()
{
    flag.store(false, std::memory_order_release);
}

ScopedCount::ScopedCount(int& depthToUse) noexcept
    : depth(depthToUse)
{
    ++depth;
}

ScopedCount::~ScopedCount()
{
    --depth;
}

} // namespace MakeASound::Hosting
