#pragma once

#include <atomic>

namespace MakeASound
{

// Raised by one thread, taken by another: what the raiser wrote before raise()
// is visible to the thread whose take() returned true. Lock-free.
class PendingFlag
{
public:
    void raise() noexcept;
    void clear() noexcept;
    bool take() noexcept;
    bool pending() const noexcept;

private:
    std::atomic<bool> flag {false};
};

} // namespace MakeASound
