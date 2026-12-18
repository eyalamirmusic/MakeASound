#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <utility>

namespace MakeASound
{

// One producer thread, one consumer thread. Audio-thread safe when T's copies and
// moves neither allocate nor free.
template <typename T, std::size_t Capacity>
class SPSCQueue
{
public:
    static_assert(Capacity >= 1, "SPSCQueue needs room for at least one element");

    // Producer thread only. Returns false and drops the item when full.
    bool push(const T& item) noexcept
    {
        const auto write = writeIndex.load(std::memory_order_relaxed);
        const auto next = increment(write);

        if (next == readIndex.load(std::memory_order_acquire))
            return false;

        buffer[write] = item;
        writeIndex.store(next, std::memory_order_release);
        return true;
    }

    // Producer thread only. A lower bound: the consumer may free more meanwhile.
    std::size_t freeSlots() const noexcept
    {
        const auto write = writeIndex.load(std::memory_order_relaxed);
        const auto read = readIndex.load(std::memory_order_acquire);
        const auto used = (write + bufferSize - read) % bufferSize;
        return Capacity - used;
    }

    // Consumer thread only. Moves the item out; leaves `out` untouched when empty.
    bool pop(T& out) noexcept
    {
        const auto read = readIndex.load(std::memory_order_relaxed);

        if (read == writeIndex.load(std::memory_order_acquire))
            return false;

        out = std::move(buffer[read]);
        readIndex.store(increment(read), std::memory_order_release);
        return true;
    }

    // Consumer thread only.
    bool peek(T& out) const noexcept
    {
        const auto read = readIndex.load(std::memory_order_relaxed);

        if (read == writeIndex.load(std::memory_order_acquire))
            return false;

        out = buffer[read];
        return true;
    }

private:
    static constexpr std::size_t bufferSize = Capacity + 1;

    static std::size_t increment(std::size_t index) noexcept
    {
        return (index + 1) % bufferSize;
    }

    std::array<T, bufferSize> buffer {};
    std::atomic<std::size_t> writeIndex {0};
    std::atomic<std::size_t> readIndex {0};
};

} // namespace MakeASound
