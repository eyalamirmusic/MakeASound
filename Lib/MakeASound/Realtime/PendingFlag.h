#pragma once

#include <atomic>

namespace MakeASound
{

// Lock-free. Writes before raise() are visible to the thread whose take() is true.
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
