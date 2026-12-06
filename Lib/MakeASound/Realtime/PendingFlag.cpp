#include "PendingFlag.h"

namespace MakeASound
{

static_assert(std::atomic<bool>::is_always_lock_free);

void PendingFlag::raise() noexcept
{
    flag.store(true, std::memory_order_release);
}

void PendingFlag::clear() noexcept
{
    flag.store(false, std::memory_order_release);
}

bool PendingFlag::take() noexcept
{
    return flag.exchange(false, std::memory_order_acq_rel);
}

bool PendingFlag::pending() const noexcept
{
    return flag.load(std::memory_order_acquire);
}

} // namespace MakeASound
