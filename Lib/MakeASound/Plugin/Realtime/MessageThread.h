#pragma once

#include <functional>
#include <memory>

namespace MakeASound
{

bool isMessageThread();

// Safe from any thread but the audio one: queuing the call allocates.
void callOnMessageThread(std::function<void()> function);

// Marks the calling thread as the message thread when this code lives in a
// dynamic library a foreign host loaded; a no-op in an executable. Idempotent.
// Host's UI thread only.
void adoptHostMessageThread();

// The inverse, for the module's exit, before the host unloads the library: takes
// down everything the host's message loop could still reach in this image (on
// Windows a message-only window and its class, whose procedure is our code; the
// deferred-call scheduler thread; the queued calls). A host scans a plugin, drops
// it and loads it again, and a window procedure left behind by the first load
// is the first message's crash. A no-op in an executable. Same thread as adopt.
void releaseHostMessageThread();

// The descriptor a host's run loop watches for the message loop and one
// non-blocking pass of that loop, in MessageThread-<platform>.cpp: Linux has
// both, everywhere else the descriptor is -1 and the pass a no-op.
int messageLoopFd();
void pumpMessageLoop();

// Pumps the message loop on the message thread until a condition holds, waking
// the moment another thread says it may: a plugin keeps its main thread while
// the waiter waits, and the waiter sees the work end at once rather than at the
// loop's next look at the condition. eacp's runEventLoopUntil alone only looks
// once a slice (20 ms), since a nested pump returns at its deadline or a stop,
// never because a callback ran; wake() posts that stop.
class MessageThreadWait
{
public:
    MessageThreadWait();
    ~MessageThreadWait();

    MessageThreadWait(const MessageThreadWait&) = delete;
    MessageThreadWait& operator=(const MessageThreadWait&) = delete;

    // Message thread, never re-entered on one object: pumps until `ready()` or
    // `timeoutMs`, and returns `ready()`. A ready() nothing wakes for is still
    // seen within a slice, so a missed wake costs latency, never the wait.
    bool until(const std::function<bool()>& ready, int timeoutMs);

    // Any thread but the audio one (it queues a call, which allocates), after
    // making ready() true. A wake that lands outside until(), before it or after
    // it, does nothing but end one slice early.
    void wake();

private:
    struct State;
    std::shared_ptr<State> state;
};

// An object of any type, owned, destroyed wherever the owner lets go of it.
using ErasedOwner = std::unique_ptr<void, void (*)(void*)>;

// Something the audio thread retires objects into for the message thread to free.
class Reclaimable
{
public:
    // Message thread, under the reclaimer's lock: hand over what is retired, if any.
    virtual ErasedOwner takeRetired() noexcept = 0;

protected:
    ~Reclaimable() = default;
};

// While registered, a message-thread sweep collects from it a few times a second.
// Register and unregister off the audio thread; unregistering waits out a sweep.
void startReclaiming(Reclaimable& reclaimable);
void stopReclaiming(Reclaimable& reclaimable);

// One sweep now, on the message thread. Returns how many objects it destroyed.
int reclaimNow();

} // namespace MakeASound
