#include "EventLoopPump.h"

#include <eacp/Core/Threads/EventLoop.h>

#include <dispatch/dispatch.h>

#include <cstdint>

namespace MakeASound::Validator
{

namespace
{
std::intptr_t pumpsStarted = 0;
std::intptr_t currentPump = 0;

void stopPump(void* context)
{
    const auto pump = reinterpret_cast<std::intptr_t>(context);

    eacp::Threads::callAsync(
        [pump]
        {
            if (pump == currentPump)
                eacp::Threads::stopEventLoop();
        });
}
} // namespace

void pumpEventLoopFor(int milliseconds)
{
    const auto pump = ++pumpsStarted;
    currentPump = pump;

    auto* queue = dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0);
    auto* timer = dispatch_source_create(
        DISPATCH_SOURCE_TYPE_TIMER, 0, DISPATCH_TIMER_STRICT, queue);
    const auto due = dispatch_time(
        DISPATCH_TIME_NOW, static_cast<std::int64_t>(milliseconds) * NSEC_PER_MSEC);

    dispatch_set_context(timer, reinterpret_cast<void*>(pump));
    dispatch_source_set_event_handler_f(timer, stopPump);
    dispatch_source_set_timer(timer, due, DISPATCH_TIME_FOREVER, 0);
    dispatch_resume(timer);

    eacp::Threads::runEventLoopFor(eacp::Time::MS {milliseconds + 1000});

    currentPump = 0;
    dispatch_source_cancel(timer);
    dispatch_release(timer);
}

} // namespace MakeASound::Validator
