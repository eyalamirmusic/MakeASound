#pragma once

// Internal to the hosted formats.

#include <cstdint>
#include <vector>

namespace MakeASound::Hosting
{

// Where in a block's event list each parameter's audio-thread write went, so a
// second write in the same block replaces the first without a search. Sized
// off the audio thread; the rest is the audio thread's, allocation-free.
class AudioWriteSlots
{
public:
    void resize(int numParameters)
    {
        stamps.assign(static_cast<size_t>(numParameters), 0u);
        slots.assign(static_cast<size_t>(numParameters), -1);
    }

    // The slot `parameter` was written to this block, or -1.
    int find(int parameter) const noexcept
    {
        auto at = static_cast<size_t>(parameter);
        return stamps[at] == serial ? slots[at] : -1;
    }

    void record(int parameter, int slot) noexcept
    {
        auto at = static_cast<size_t>(parameter);
        stamps[at] = serial;
        slots[at] = slot;
    }

    // Forgets every write: the list they point into was emptied.
    void nextBlock() noexcept { ++serial; }

private:
    std::vector<uint32_t> stamps;
    std::vector<int> slots;
    uint32_t serial = 1;
};

} // namespace MakeASound::Hosting
