#include "MessageThread.h"
#include "MessageThreadPlatform.h"

#include "../../Common/Common.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <eacp/Core/Utils/Singleton.h>

namespace MakeASound
{

namespace
{
class Reclaimer
{
public:
    void add(Reclaimable& reclaimable)
    {
        {
            auto lock = eacp::Threads::ScopedLock(mutex);
            registered.add(&reclaimable);

            if (ticking)
                return;

            ticking = true;
        }

        scheduleTick();
    }

    void remove(Reclaimable& reclaimable)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        registered.removeAllMatches(&reclaimable);
    }

    int sweep()
    {
        // Destroyed outside the lock: a retired object's destructor may well
        // register or unregister a swap of its own.
        auto garbage = takeRetired();
        return garbage.size();
    }

private:
    Vector<ErasedOwner> takeRetired()
    {
        auto garbage = Vector<ErasedOwner>();
        auto lock = eacp::Threads::ScopedLock(mutex);

        for (auto* reclaimable: registered)
            if (auto retired = reclaimable->takeRetired())
                garbage.add(std::move(retired));

        return garbage;
    }

    void tick()
    {
        sweep();

        {
            auto lock = eacp::Threads::ScopedLock(mutex);
            ticking = !registered.empty();

            if (!ticking)
                return;
        }

        scheduleTick();
    }

    static void scheduleTick()
    {
        eacp::Threads::callAfter(
            eacp::Time::MS {tickIntervalMs},
            [] { eacp::Singleton::getImmortal<Reclaimer>().tick(); });
    }

    static constexpr int tickIntervalMs = 250;

    eacp::Threads::Mutex mutex;
    Vector<Reclaimable*> registered;
    bool ticking = false;
};

Reclaimer& getReclaimer()
{
    return eacp::Singleton::getImmortal<Reclaimer>();
}
} // namespace

bool isMessageThread()
{
    return eacp::Threads::isMainThread();
}

void callOnMessageThread(std::function<void()> function)
{
    eacp::Threads::callAsync(std::move(function));
}

void adoptHostMessageThread()
{
    if (eacp::Platform::isDLL())
        eacp::Threads::attachCurrentThreadAsMain();
}

void releaseHostMessageThread()
{
    if (eacp::Platform::isDLL())
        eacp::Threads::detachCurrentThreadAsMain();
}

void startReclaiming(Reclaimable& reclaimable)
{
    getReclaimer().add(reclaimable);
}

void stopReclaiming(Reclaimable& reclaimable)
{
    getReclaimer().remove(reclaimable);
}

int reclaimNow()
{
    return getReclaimer().sweep();
}

// Message thread only, both of them: until() writes them and the call wake()
// queues reads them, on the same thread, so neither needs to be atomic.
struct MessageThreadWait::State
{
    bool waiting = false;
    bool canStop = false;
};

MessageThreadWait::MessageThreadWait()
    : state(std::make_shared<State>())
{
}

MessageThreadWait::~MessageThreadWait() = default;

bool MessageThreadWait::until(const std::function<bool()>& ready, int timeoutMs)
{
    struct Waiting
    {
        explicit Waiting(State& stateToUse)
            : current(stateToUse)
        {
            current.canStop = Detail::canStopNestedPump();
            current.waiting = true;
        }

        ~Waiting() { current.waiting = false; }

        State& current;
    };

    auto scope = Waiting {*state};
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {timeoutMs});
}

void MessageThreadWait::wake()
{
    // Runs inside until()'s pump when it lands while waiting, so the stop ends
    // that pump; runEventLoopUntil then looks at ready() and returns or pumps
    // again. The shared state keeps a late call safe after the waiter is gone.
    eacp::Threads::callAsync(
        [current = state]
        {
            if (current->waiting && current->canStop)
                eacp::Threads::stopEventLoop();
        });
}

} // namespace MakeASound
