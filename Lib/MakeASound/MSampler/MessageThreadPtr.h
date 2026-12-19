#pragma once

#include <memory>
#include <utility>

namespace MakeASound::MSampler
{

namespace detail
{
void trackMessageThreadPtr(std::shared_ptr<const void> ptr);
} // namespace detail

// Message thread. Returns how many it destroyed; loop until 0 to drain a chain.
int reapMessageThreadPtrsNow();

// Not on the audio thread. Any thread may then copy and drop the result.
template <typename T, typename... Args>
std::shared_ptr<T> makeMessageThreadPtr(Args&&... args)
{
    auto ptr = std::make_shared<T>(std::forward<Args>(args)...);
    detail::trackMessageThreadPtr(ptr);
    return ptr;
}

} // namespace MakeASound::MSampler
