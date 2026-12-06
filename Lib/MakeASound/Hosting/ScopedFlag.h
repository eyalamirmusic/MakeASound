#pragma once

#include <atomic>

namespace MakeASound::Hosting
{

// Set for its lifetime, seq_cst so a thread holding the audio side off sees it
// before anything this thread reads next.
class ScopedFlag
{
public:
    explicit ScopedFlag(std::atomic<bool>& flagToUse) noexcept;
    ~ScopedFlag();

    ScopedFlag(const ScopedFlag&) = delete;
    ScopedFlag& operator=(const ScopedFlag&) = delete;

private:
    std::atomic<bool>& flag;
};

// Counts one level of a nesting depth for its lifetime. Not atomic: the depth
// belongs to one thread.
class ScopedCount
{
public:
    explicit ScopedCount(int& depthToUse) noexcept;
    ~ScopedCount();

    ScopedCount(const ScopedCount&) = delete;
    ScopedCount& operator=(const ScopedCount&) = delete;

private:
    int& depth;
};

} // namespace MakeASound::Hosting
