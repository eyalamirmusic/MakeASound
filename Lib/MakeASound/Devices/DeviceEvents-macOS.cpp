#include "DeviceEvents.h"
#include "AudioObjectProperties-macOS.h"

#include <Block.h>
#include <CoreAudio/CoreAudio.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <memory>
#include <vector>

namespace MakeASound
{

namespace
{
// The block keeps its own copy of onEvent, so a call that outlives the listener is
// safe. The caller releases it.
AudioObjectPropertyListenerBlock copyListenerBlock(std::function<void()> onEvent)
{
    return Block_copy(^(UInt32, const AudioObjectPropertyAddress*) {
      onEvent();
    });
}

class PropertyListener
{
public:
    PropertyListener(AudioObjectID objectToUse,
                     AudioObjectPropertySelector selector,
                     AudioObjectPropertyScope scope,
                     const std::function<void()>& onEvent)
        : object(objectToUse)
        , address {selector, scope, kAudioObjectPropertyElementMain}
        , block(copyListenerBlock(onEvent))
        , listening(AudioObjectAddPropertyListenerBlock(
                        object, &address, getQueue(), block)
                    == noErr)
    {
    }

    ~PropertyListener()
    {
        if (listening)
            AudioObjectRemovePropertyListenerBlock(
                object, &address, getQueue(), block);

        Block_release(block);
    }

    PropertyListener(const PropertyListener&) = delete;
    PropertyListener& operator=(const PropertyListener&) = delete;

    AudioObjectID getObject() const { return object; }
    bool isListening() const { return listening; }

private:
    static dispatch_queue_t getQueue()
    {
        return dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
    }

    AudioObjectID object;
    AudioObjectPropertyAddress address;
    AudioObjectPropertyListenerBlock block;
    bool listening;
};

class CoreAudioDeviceEvents final : public DeviceEvents
{
public:
    explicit CoreAudioDeviceEvents(const std::function<void()>& onEventToUse)
        : onEvent(onEventToUse)
        , deviceList(listenToSystem(kAudioHardwarePropertyDevices))
        , defaultOutput(listenToSystem(kAudioHardwarePropertyDefaultOutputDevice))
        , defaultInput(listenToSystem(kAudioHardwarePropertyDefaultInputDevice))
    {
    }

    bool isListening() const
    {
        return deviceList->isListening() && defaultOutput->isListening()
               && defaultInput->isListening();
    }

    // A device can gain or lose a direction while it stays in the list.
    void followDevices() override
    {
        auto present = getObjectPropertyArray<AudioObjectID>(
            kAudioObjectSystemObject, kAudioHardwarePropertyDevices);

        auto contains = [](const auto& ids, AudioObjectID id)
        { return std::find(ids.begin(), ids.end(), id) != ids.end(); };

        std::erase_if(streamLists,
                      [&](const auto& listener)
                      { return !contains(present, listener->getObject()); });

        auto followed = std::vector<AudioObjectID> {};

        for (const auto& listener: streamLists)
            followed.push_back(listener->getObject());

        for (auto id: present)
            if (!contains(followed, id))
                streamLists.push_back(std::make_unique<PropertyListener>(
                    id,
                    kAudioDevicePropertyStreams,
                    kAudioObjectPropertyScopeWildcard,
                    onEvent));
    }

private:
    std::unique_ptr<PropertyListener>
        listenToSystem(AudioObjectPropertySelector selector) const
    {
        return std::make_unique<PropertyListener>(kAudioObjectSystemObject,
                                                  selector,
                                                  kAudioObjectPropertyScopeGlobal,
                                                  onEvent);
    }

    std::function<void()> onEvent;

    std::unique_ptr<PropertyListener> deviceList;
    std::unique_ptr<PropertyListener> defaultOutput;
    std::unique_ptr<PropertyListener> defaultInput;
    std::vector<std::unique_ptr<PropertyListener>> streamLists;
};
} // namespace

OwningPointer<DeviceEvents> watchDeviceEvents(const std::function<void()>& onEvent)
{
    auto events = EA::makeOwned<CoreAudioDeviceEvents>(onEvent);

    if (!events->isListening())
        return {};

    return events;
}

} // namespace MakeASound
