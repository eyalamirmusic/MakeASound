#include "MessageThreadPtr.h"

#include "../Common/Common.h"

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Timer.h>
#include <eacp/Core/Utils/Singleton.h>

#include <algorithm>

namespace MakeASound::MSampler
{

namespace
{
// The garbage collector behind makeMessageThreadPtr(): it holds a copy of every
// tracked shared_ptr and, on a message-thread timer, releases the ones it alone
// still owns (use_count() == 1). Dropping that last reference runs the
// destructor right here, on the message thread, never on the audio thread, which
// only ever holds references that are not the last.
//
// use_count() == 1 is exactly "no one but the reaper": a pointer still in a
// voice, in a queued command or in the game's hands reads 2 or more and stays.
// Once it reads 1 no other thread can copy it any more, so the release is safe.
//
// One per process, immortal (eacp::Singleton::getImmortal), so it outlives every
// pointer it tracks and nothing of it runs at exit.
class Reaper
{
public:
    Reaper()
        : timer([this] { reap(); }, eacp::Time::MS {pollIntervalMs})
    {
    }

    void track(std::shared_ptr<const void> ptr)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        tracked.add(std::move(ptr));
    }

    int reap()
    {
        // Destroyed outside the lock: a destructor may track or release another
        // pointer on this thread.
        auto unowned = takeUnowned();
        return static_cast<int>(unowned.size());
    }

private:
    Vector<std::shared_ptr<const void>> takeUnowned()
    {
        auto lock = eacp::Threads::ScopedLock(mutex);

        auto firstUnowned =
            std::partition(tracked.begin(),
                           tracked.end(),
                           [](const std::shared_ptr<const void>& ptr)
                           { return ptr.use_count() != 1; });

        auto unowned = Vector<std::shared_ptr<const void>>();

        for (auto it = firstUnowned; it != tracked.end(); ++it)
            unowned.add(std::move(*it));

        tracked.erase(firstUnowned, tracked.end());
        return unowned;
    }

    static constexpr int pollIntervalMs = 250;

    eacp::Threads::Mutex mutex;
    Vector<std::shared_ptr<const void>> tracked;

    // Last, so the mutex and the list exist before the timer can first fire.
    eacp::Threads::Timer timer;
};

Reaper& getReaper()
{
    return eacp::Singleton::getImmortal<Reaper>();
}
} // namespace

namespace detail
{
void trackMessageThreadPtr(std::shared_ptr<const void> ptr)
{
    if (ptr != nullptr)
        getReaper().track(std::move(ptr));
}
} // namespace detail

int reapMessageThreadPtrsNow()
{
    return getReaper().reap();
}

} // namespace MakeASound::MSampler
