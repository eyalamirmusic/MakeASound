#include "MessageThread.h"
#include "MessageThreadPlatform.h"

namespace MakeASound
{

// macOS and iOS stop only a nested runFor (a stop never reaches [NSApp run]
// while one is on top); Windows posts its own message that only the innermost
// runFor answers.
bool Detail::canStopNestedPump()
{
    return true;
}

int messageLoopFd()
{
    return -1;
}

void pumpMessageLoop()
{
}

} // namespace MakeASound
