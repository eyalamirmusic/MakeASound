#include "EventLoopPump.h"

#include <eacp/Core/Threads/EventLoop.h>

namespace MakeASound::Validator
{

void pumpEventLoopFor(int milliseconds)
{
    eacp::Threads::runEventLoopFor(eacp::Time::MS {milliseconds});
}

} // namespace MakeASound::Validator
