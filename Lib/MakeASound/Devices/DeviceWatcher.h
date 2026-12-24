#pragma once

#include "../Common/Common.h"
#include "DeviceInfo.h"

#include <functional>
#include <memory>

namespace MakeASound
{

class EndpointSource;

struct DeviceChange
{
    enum class Type
    {
        EndpointAdded,

        // Carries the default's new endpoint; its id is not valid where none is left.
        DefaultChanged,

        EndpointRemoved
    };

    bool operator==(const DeviceChange& other) const;

    Type type {Type::EndpointAdded};

    // endpoint.id.input is the direction.
    EndpointInfo endpoint;
};

// In the order of DeviceChange::Type: a new default is already known, and is
// reported before the endpoint it replaces goes.
Vector<DeviceChange> findDeviceChanges(const Vector<EndpointInfo>& before,
                                       const Vector<EndpointInfo>& after);

using DeviceChangeCallback = std::function<void(const Vector<DeviceChange>&)>;

// Reports endpoints that come and go. See README.md for the platforms with events.
class DeviceWatcher
{
public:
    // Takes a first list, and blocks for it. Unknown picks the backend a new
    // DeviceManager would; ids match only between equal backends.
    explicit DeviceWatcher(Backend backend = Backend::Unknown);

    // For tests; made, used and destroyed on the watcher's thread.
    using SourceFactory = std::function<OwningPointer<EndpointSource>()>;
    explicit DeviceWatcher(const SourceFactory& makeSource);

    // As stop().
    ~DeviceWatcher();

    DeviceWatcher(const DeviceWatcher&) = delete;
    DeviceWatcher& operator=(const DeviceWatcher&) = delete;

    // Calls back on the watcher's own thread, holding no lock, one batch at a time,
    // with what changed since getEndpoints(). Any DeviceManager method may be called
    // from there. NOT_SUPPORTED where the platform has no device events: the
    // callback is kept, and only refresh() finds changes.
    Error start(const DeviceChangeCallback& cb);

    // Waits for a callback in flight, so hold no lock that one takes. From inside
    // the callback, where destroying the watcher is safe too, it returns at once.
    void stop();

    // Looks for changes now, as if the platform had reported one.
    void refresh();

    // Moves only just before a callback, so it is stable until start().
    Vector<EndpointInfo> getEndpoints() const;

private:
    struct State;

    std::shared_ptr<State> state;
};

} // namespace MakeASound
