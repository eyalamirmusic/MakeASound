#pragma once

#include <atomic>

namespace MakeASound
{

// Raised by one thread, taken by another: what the raiser wrote before raise()
// is visible to the thread whose take() returned true. Lock-free.
class PendingFlag
{
public:
    void raise() noexcept { flag.store(true, std::memory_order_release); }
    void clear() noexcept { flag.store(false, std::memory_order_release); }
    bool take() noexcept { return flag.exchange(false, std::memory_order_acq_rel); }
    bool pending() const noexcept { return flag.load(std::memory_order_acquire); }

private:
    static_assert(std::atomic<bool>::is_always_lock_free);

    std::atomic<bool> flag {false};
};

} // namespace MakeASound
