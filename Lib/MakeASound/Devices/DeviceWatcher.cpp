#include "DeviceWatcher.h"
#include "BurstTimer.h"
#include "EndpointSource.h"
#include "../Common/Clock.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Utils/Time.h>

#include <utility>

namespace MakeASound
{

namespace
{
constexpr auto kReadAttempts = 10;

const EndpointInfo* findById(const Vector<EndpointInfo>& endpoints,
                             const EndpointId& id)
{
    for (const auto& endpoint: endpoints)
        if (endpoint.id == id)
            return &endpoint;

    return nullptr;
}

const EndpointInfo* findDefault(const Vector<EndpointInfo>& endpoints, bool input)
{
    for (const auto& endpoint: endpoints)
        if (endpoint.isDefault && endpoint.id.input == input)
            return &endpoint;

    return nullptr;
}

EndpointInfo makeNoEndpoint(const EndpointId& previous)
{
    auto none = EndpointInfo {};
    none.id.backend = previous.backend;
    none.id.input = previous.input;

    return none;
}
} // namespace

bool DeviceChange::operator==(const DeviceChange& other) const
{
    return type == other.type && endpoint.id == other.endpoint.id;
}

Vector<DeviceChange> findDeviceChanges(const Vector<EndpointInfo>& before,
                                       const Vector<EndpointInfo>& after)
{
    auto changes = Vector<DeviceChange> {};

    for (const auto& endpoint: after)
        if (findById(before, endpoint.id) == nullptr)
            changes.add({DeviceChange::Type::EndpointAdded, endpoint});

    for (auto input: {false, true})
    {
        const auto* previous = findDefault(before, input);
        const auto* current = findDefault(after, input);

        if (current != nullptr
            && (previous == nullptr || previous->id != current->id))
            changes.add({DeviceChange::Type::DefaultChanged, *current});

        if (current == nullptr && previous != nullptr)
            changes.add(
                {DeviceChange::Type::DefaultChanged, makeNoEndpoint(previous->id)});
    }

    for (const auto& endpoint: before)
        if (findById(after, endpoint.id) == nullptr)
            changes.add({DeviceChange::Type::EndpointRemoved, endpoint});

    return changes;
}

struct DeviceWatcher::State
{
    using Lock = eacp::Threads::ScopedLock;
    using SharedCallback = std::shared_ptr<const DeviceChangeCallback>;

    void addEvent()
    {
        {
            auto lock = Lock(mutex);
            burst.add(steadyNowUs());
        }

        changed.notifyAll();
    }

    void run(const SourceFactory& makeSource, const std::function<void()>& onEvent)
    {
        auto source = makeSource();
        auto hasEvents = source->watch(onEvent);

        auto initial = Vector<EndpointInfo> {};
        auto error = source->read(initial);

        auto lock = Lock(mutex);
        endpoints = initial;

        if (error != Error::NoError)
            status = error;
        else if (hasEvents)
            status = Error::NoError;

        ready = true;
        changed.notifyAll();

        while (waitUntilDue(lock))
            look(*source, lock);
    }

    // False once the watcher is gone.
    bool waitUntilDue(Lock& lock)
    {
        while (!quit)
        {
            auto now = steadyNowUs();

            if (callback == nullptr || !burst.isPending())
                changed.wait(lock);
            else if (burst.isDue(now))
                return true;
            else
                changed.waitFor(
                    lock, eacp::Time::MS {(burst.getDueTime() - now) / 1000 + 1});
        }

        return false;
    }

    void look(EndpointSource& source, Lock& lock)
    {
        burst.clear();
        lock.unlock();

        auto current = Vector<EndpointInfo> {};
        auto error = source.read(current);

        lock.lock();

        if (error != Error::NoError)
        {
            if (++failedReads < kReadAttempts)
                burst.add(steadyNowUs());
            else
                failedReads = 0;

            return;
        }

        failedReads = 0;

        if (callback == nullptr)
        {
            burst.add(steadyNowUs());
            return;
        }

        auto changes = findDeviceChanges(endpoints, current);
        endpoints = current;

        if (!changes.empty())
            deliver(changes, lock);
    }

    void deliver(const Vector<DeviceChange>& changes, Lock& lock)
    {
        auto current = callback;
        delivering = true;
        lock.unlock();

        (*current)(changes);
        current = {};

        lock.lock();
        delivering = false;
        changed.notifyAll();
    }

    void stop(bool andQuit)
    {
        auto released = SharedCallback {};
        auto lock = Lock(mutex);

        released.swap(callback);
        quit = quit || andQuit;
        changed.notifyAll();

        if (!thread.isCurrentThread())
            changed.wait(lock, [this] { return !delivering; });
    }

    mutable eacp::Threads::Mutex mutex;
    eacp::Threads::ConditionVariable changed;

    SharedCallback callback;
    Vector<EndpointInfo> endpoints;
    BurstTimer burst;
    Error status {Error::NOT_SUPPORTED};
    int failedReads = 0;
    bool ready = false;
    bool delivering = false;
    bool quit = false;

    eacp::Threads::Thread thread {
        eacp::Threads::ThreadOptions {.name = "Audio Device Watcher"}};
};

DeviceWatcher::DeviceWatcher(Backend backend)
    : DeviceWatcher([backend] { return makeEndpointSource(backend); })
{
}

DeviceWatcher::DeviceWatcher(const SourceFactory& makeSource)
    : state(std::make_shared<State>())
{
    if (eacp::Platform::isWeb() || !eacp::Platform::hasThreads())
        return;

    // The thread owns the state too: it can outlive a watcher destroyed from its own
    // callback. Events only borrow it, or a late one would keep it alive.
    auto onEvent = [weak = std::weak_ptr<State>(state)]
    {
        if (auto owner = weak.lock())
            owner->addEvent();
    };

    state->thread.start([owner = state, makeSource, onEvent]
                        { owner->run(makeSource, onEvent); });

    auto lock = State::Lock(state->mutex);
    state->changed.wait(lock, [this] { return state->ready; });
}

DeviceWatcher::~DeviceWatcher()
{
    state->stop(true);

    if (state->thread.isCurrentThread())
        state->thread.detach();
    else
        state->thread.join();
}

Error DeviceWatcher::start(const DeviceChangeCallback& cb)
{
    stop();

    auto lock = State::Lock(state->mutex);

    if (cb)
        state->callback = std::make_shared<const DeviceChangeCallback>(cb);

    state->burst.add(steadyNowUs());
    state->changed.notifyAll();

    return state->status;
}

void DeviceWatcher::stop()
{
    state->stop(false);
}

void DeviceWatcher::refresh()
{
    state->addEvent();
}

Vector<EndpointInfo> DeviceWatcher::getEndpoints() const
{
    auto lock = State::Lock(state->mutex);
    return state->endpoints;
}

} // namespace MakeASound
