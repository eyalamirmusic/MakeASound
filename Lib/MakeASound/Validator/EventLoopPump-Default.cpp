#include "EventLoopPump.h"

#include <eacp/Core/Threads/EventLoop.h>

#include <chrono>

namespace MakeASound::Validator
{

void pumpEventLoopFor(int milliseconds)
{
    using Clock = std::chrono::steady_clock;
    const auto end = Clock::now() + std::chrono::milliseconds(milliseconds);

    do
    {
        const auto left =
            std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now());
        const auto slice = left.count() > 0 ? static_cast<int>(left.count()) : 1;
        eacp::Threads::runEventLoopFor(eacp::Time::MS {slice});
    } while (Clock::now() < end);
}

} // namespace MakeASound::Validator
