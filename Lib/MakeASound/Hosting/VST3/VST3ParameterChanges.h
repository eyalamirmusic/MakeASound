#pragma once

// Include after VST3Common.h. Internal to the VST3 format.

#include <pluginterfaces/vst/ivstparameterchanges.h>

#include <vector>

namespace MakeASound::Hosting
{

// The IParameterChanges a hosted VST3's process() reads (the host's input) or
// writes (the plugin's output), with fixed room: reserved on the message thread,
// then filled, read and cleared on the audio thread without allocating, where
// the SDK's own grows a queue past five points. Past its room, a new queue or
// point is refused (null, kResultFalse) and counted, never allocated.
//
// The points share one pool. A queue that fills moves to room twice its size at
// the pool's end, so reserve(queues, points) holds any spread of `points`
// points over at most `queues` queues. Its lifetime is its owner's: the
// reference count is not one.
class VST3ParameterChanges : public Steinberg::Vst::IParameterChanges
{
public:
    VST3ParameterChanges() = default;

    VST3ParameterChanges(const VST3ParameterChanges&) = delete;
    VST3ParameterChanges& operator=(const VST3ParameterChanges&) = delete;

    virtual ~VST3ParameterChanges() = default;

    // Room for `maxQueues` parameters and `maxPoints` points, emptied. Message
    // thread, never while a block runs: it allocates.
    void reserve(int maxQueues, int maxPoints);

    // Every queue gone, the room kept.
    void clear() noexcept;

    // A point for `id` at `offset`, replacing one already there, as the
    // interface's addPoint does. False when there is no room.
    bool addPoint(Steinberg::Vst::ParamID id,
                  int offset,
                  Steinberg::Vst::ParamValue value) noexcept;

    // The same, but a point already at `offset` stands. True when one does.
    bool addPointIfFree(Steinberg::Vst::ParamID id,
                        int offset,
                        Steinberg::Vst::ParamValue value) noexcept;

    // Queues and points refused since the last call, then zero.
    int takeRefused() noexcept;

    Steinberg::int32 PLUGIN_API getParameterCount() override;
    Steinberg::Vst::IParamValueQueue* PLUGIN_API
        getParameterData(Steinberg::int32 index) override;
    Steinberg::Vst::IParamValueQueue* PLUGIN_API
        addParameterData(const Steinberg::Vst::ParamID& id,
                         Steinberg::int32& index) override;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID queryIid,
                                                 void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

private:
    struct Point
    {
        Steinberg::int32 offset = 0;
        Steinberg::Vst::ParamValue value = 0.0;
    };

    class Queue final : public Steinberg::Vst::IParamValueQueue
    {
    public:
        Steinberg::Vst::ParamID PLUGIN_API getParameterId() override { return id; }
        Steinberg::int32 PLUGIN_API getPointCount() override { return count; }
        Steinberg::tresult PLUGIN_API getPoint(Steinberg::int32 index,
                                               Steinberg::int32& sampleOffset,
                                               Steinberg::Vst::ParamValue& value) override;
        Steinberg::tresult PLUGIN_API addPoint(Steinberg::int32 sampleOffset,
                                               Steinberg::Vst::ParamValue value,
                                               Steinberg::int32& index) override;

        Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID queryIid,
                                                     void** obj) override;
        Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
        Steinberg::uint32 PLUGIN_API release() override { return 1; }

        VST3ParameterChanges* owner = nullptr;
        Steinberg::Vst::ParamID id = 0;
        int begin = 0;
        int count = 0;
        int capacity = 0;
    };

    Queue* queueFor(Steinberg::Vst::ParamID id, Steinberg::int32& index) noexcept;
    bool insert(Queue& queue,
                int offset,
                Steinberg::Vst::ParamValue value,
                bool replace,
                Steinberg::int32& index) noexcept;

    std::vector<Queue> queues;
    std::vector<Point> pool;
    int used = 0;
    int poolUsed = 0;
    int refused = 0;
};

} // namespace MakeASound::Hosting
