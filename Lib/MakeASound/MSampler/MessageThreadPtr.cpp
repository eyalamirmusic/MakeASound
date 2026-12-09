#include "MessageThreadPtr.h"

#include "../Common/Common.h"

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Utils/Singleton.h>

#include <algorithm>
#include <utility>

namespace MakeASound::MSampler
{

namespace
{
// The garbage collector behind makeMessageThreadPtr(): it holds a copy of every
// tracked shared_ptr and, in passes on the message thread, releases the ones it
// alone still owns (use_count() == 1). Dropping that last reference runs the
// destructor right here, on the message thread, never on the audio thread, which
// only ever holds references that are not the last.
//
// use_count() == 1 is exactly "no one but the reaper": a pointer still in a
// voice, in a queued command or in the game's hands reads 2 or more and stays.
// Once it reads 1 no other thread can copy it any more, so the release is safe.
//
// A pass is a one-shot callAfter, scheduled only while something is tracked, so
// an idle reaper leaves nothing pending: no repeating timer to keep a web
// runtime alive past main().
//
// One per process, immortal (eacp::Singleton::getImmortal), so it outlives every
// pointer it tracks and nothing of it runs at exit.
class Reaper
{
public:
    void track(std::shared_ptr<const void> ptr)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        tracked.add(std::move(ptr));
        lock.unlock();

        schedulePass();
    }

    int reap()
    {
        // Destroyed outside the lock: a destructor may track or release another
        // pointer on this thread.
        auto unowned = takeUnowned();
        return static_cast<int>(unowned.size());
    }

private:
    // Shared by every copy of a pass's callback, so it ends once that pass has
    // run, or was dropped unrun by a scheduler that stopped; either way the next
    // track() can schedule another, and only a pass that ran schedules its own
    // successor.
    struct Pass
    {
        ~Pass() { reaper.endPass(ran); }

        Reaper& reaper;
        bool ran = false;
    };

    // callAfter is called outside the lock, since a dropped pass takes it from
    // inside the scheduler.
    void schedulePass()
    {
        auto lock = eacp::Threads::ScopedLock(mutex);

        if (std::exchange(passPending, true))
            return;

        lock.unlock();

        auto pass = std::make_shared<Pass>(*this);
        eacp::Threads::callAfter(eacp::Time::MS {pollIntervalMs},
                                 [pass]
                                 {
                                     pass->reaper.reap();
                                     pass->ran = true;
                                 });
    }

    void endPass(bool ran)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        passPending = false;
        auto again = ran && !tracked.empty();
        lock.unlock();

        if (again)
            schedulePass();
    }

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
    bool passPending = false;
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
