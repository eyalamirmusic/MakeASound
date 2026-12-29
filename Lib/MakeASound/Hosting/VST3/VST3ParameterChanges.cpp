#include "../../Plugin/VST3/VST3Common.h"
#include "VST3ParameterChanges.h"

#include <algorithm>

namespace MakeASound::Hosting
{

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace
{
// The room a queue first takes from the pool; each move doubles it.
constexpr int firstQueueRoom = 2;
} // namespace

void VST3ParameterChanges::reserve(int maxQueues, int maxPoints)
{
    auto numQueues = std::max(0, maxQueues);
    auto numPoints = std::max(0, maxPoints);

    queues.assign(static_cast<size_t>(numQueues), Queue {});

    for (auto& queue: queues)
        queue.owner = this;

    // A queue's rooms, doubling from firstQueueRoom, add up to less than four
    // times what it holds plus its first room.
    pool.assign(static_cast<size_t>(4 * numPoints + firstQueueRoom * numQueues),
                Point {});
    used = 0;
    poolUsed = 0;
    refused = 0;
}

void VST3ParameterChanges::clear() noexcept
{
    used = 0;
    poolUsed = 0;
}

int VST3ParameterChanges::takeRefused() noexcept
{
    auto count = refused;
    refused = 0;
    return count;
}

bool VST3ParameterChanges::addPoint(ParamID id, int offset, ParamValue value) noexcept
{
    auto index = int32 {};
    auto* queue = queueFor(id, index);
    return queue != nullptr && insert(*queue, offset, value, true, index);
}

bool VST3ParameterChanges::addPointIfFree(ParamID id,
                                          int offset,
                                          ParamValue value) noexcept
{
    auto index = int32 {};
    auto* queue = queueFor(id, index);
    return queue != nullptr && insert(*queue, offset, value, false, index);
}

int32 PLUGIN_API VST3ParameterChanges::getParameterCount()
{
    return used;
}

IParamValueQueue* PLUGIN_API VST3ParameterChanges::getParameterData(int32 index)
{
    if (index < 0 || index >= used)
        return nullptr;

    return &queues[static_cast<size_t>(index)];
}

IParamValueQueue* PLUGIN_API VST3ParameterChanges::addParameterData(const ParamID& id,
                                                                    int32& index)
{
    return queueFor(id, index);
}

tresult PLUGIN_API VST3ParameterChanges::queryInterface(const TUID queryIid,
                                                         void** obj)
{
    if (FUnknownPrivate::iidEqual(queryIid, IParameterChanges::iid)
        || FUnknownPrivate::iidEqual(queryIid, FUnknown::iid))
    {
        *obj = static_cast<IParameterChanges*>(this);
        return kResultOk;
    }

    *obj = nullptr;
    return kNoInterface;
}

VST3ParameterChanges::Queue* VST3ParameterChanges::queueFor(ParamID id,
                                                            int32& index) noexcept
{
    for (auto i = 0; i < used; ++i)
    {
        if (queues[static_cast<size_t>(i)].id == id)
        {
            index = i;
            return &queues[static_cast<size_t>(i)];
        }
    }

    if (used >= static_cast<int>(queues.size()))
    {
        ++refused;
        return nullptr;
    }

    auto& queue = queues[static_cast<size_t>(used)];
    queue.id = id;
    queue.begin = 0;
    queue.count = 0;
    queue.capacity = 0;
    index = used++;
    return &queue;
}

bool VST3ParameterChanges::insert(Queue& queue,
                                  int offset,
                                  ParamValue value,
                                  bool replace,
                                  int32& index) noexcept
{
    auto* points = pool.data() + queue.begin;
    auto at = 0;

    while (at < queue.count && points[at].offset < offset)
        ++at;

    if (at < queue.count && points[at].offset == offset)
    {
        if (replace)
            points[at].value = value;

        index = at;
        return true;
    }

    if (queue.count == queue.capacity)
    {
        auto grown = std::max(firstQueueRoom, queue.capacity * 2);

        if (poolUsed + grown > static_cast<int>(pool.size()))
        {
            ++refused;
            return false;
        }

        std::copy(points, points + queue.count, pool.data() + poolUsed);
        queue.begin = poolUsed;
        queue.capacity = grown;
        poolUsed += grown;
        points = pool.data() + queue.begin;
    }

    std::copy_backward(points + at, points + queue.count, points + queue.count + 1);
    points[at] = Point {static_cast<int32>(offset), value};
    ++queue.count;
    index = at;
    return true;
}

tresult PLUGIN_API VST3ParameterChanges::Queue::getPoint(int32 index,
                                                         int32& sampleOffset,
                                                         ParamValue& value)
{
    if (index < 0 || index >= count)
        return kResultFalse;

    const auto& point = owner->pool[static_cast<size_t>(begin + index)];
    sampleOffset = point.offset;
    value = point.value;
    return kResultTrue;
}

tresult PLUGIN_API VST3ParameterChanges::Queue::addPoint(int32 sampleOffset,
                                                         ParamValue value,
                                                         int32& index)
{
    return owner->insert(*this, sampleOffset, value, true, index) ? kResultTrue
                                                                   : kResultFalse;
}

tresult PLUGIN_API VST3ParameterChanges::Queue::queryInterface(const TUID queryIid,
                                                               void** obj)
{
    if (FUnknownPrivate::iidEqual(queryIid, IParamValueQueue::iid)
        || FUnknownPrivate::iidEqual(queryIid, FUnknown::iid))
    {
        *obj = static_cast<IParamValueQueue*>(this);
        return kResultOk;
    }

    *obj = nullptr;
    return kNoInterface;
}

} // namespace MakeASound::Hosting
