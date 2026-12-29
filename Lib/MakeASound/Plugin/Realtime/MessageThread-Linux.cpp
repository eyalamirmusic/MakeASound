#include "MessageThread.h"
#include "MessageThreadPlatform.h"

#include <eacp/Core/Threads/EventLoop-Linux.h>

namespace MakeASound
{

// eacp's Linux quit clears the one running flag every loop of the thread
// shares, so a stop inside a nested pump ends the loop around it too.
bool Detail::canStopNestedPump()
{
    return !eacp::Threads::isEventLoopRunning();
}

int messageLoopFd()
{
    return eacp::Threads::getEventLoopFd();
}

void pumpMessageLoop()
{
    eacp::Threads::pumpEventLoop();
}

} // namespace MakeASound
