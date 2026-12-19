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
        auto destroyedAfterUnlock = takeUnowned();
        return static_cast<int>(destroyedAfterUnlock.size());
    }

private:
    struct Pass
    {
        ~Pass() { reaper.endPass(ran); }

        Reaper& reaper;
        bool ran = false;
    };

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
