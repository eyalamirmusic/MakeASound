#pragma once

#include <atomic>

// Points where a test can hold a thread to force an interleaving. Tests only.
namespace MakeASound::TestPoints
{
// Called on the thread that reached the point, and may block it.
using Handler = void (*)(const char* name, const void* object);

inline std::atomic<Handler> handler {nullptr};

inline void reach(const char* name, const void* object) noexcept
{
    if (auto* installed = handler.load(std::memory_order_acquire))
        installed(name, object);
}
} // namespace MakeASound::TestPoints
