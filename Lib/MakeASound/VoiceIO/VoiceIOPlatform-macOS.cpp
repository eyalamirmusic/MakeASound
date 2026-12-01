#include "VoiceIOPlatform.h"
#include "../Devices/CoreAudioDevices-macOS.h"

#include <CoreAudio/CoreAudio.h>

#include <vector>

namespace MakeASound::VoiceIO
{
namespace
{
// A side the host left on the system default is not pinned: the unit opens on the
// default by itself, and a new default re-opens it there. A side naming another
// device is pinned to it.
std::optional<AudioObjectID>
    findPinnedDevice(const std::optional<StreamParameters>& side, bool input)
{
    if (!side.has_value())
        return std::nullopt;

    const auto& device = side->device;

    if (input ? device.isDefaultInput : device.isDefaultOutput)
        return std::nullopt;

    return findCoreAudioDeviceByName(device.name);
}

AudioObjectPropertyAddress globalAddress(AudioObjectPropertySelector selector)
{
    return {
        selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
}

class MacWatcher final : public PlatformWatcher
{
public:
    MacWatcher(const StreamConfig& config, const PlatformEventHandler& handlerToUse)
        : handler(handlerToUse)
    {
        auto pinnedInput = findPinnedDevice(config.input, true);
        auto pinnedOutput = findPinnedDevice(config.output, false);

        if (!pinnedInput)
            listen(kAudioObjectSystemObject,
                   globalAddress(kAudioHardwarePropertyDefaultInputDevice));

        if (!pinnedOutput)
            listen(kAudioObjectSystemObject,
                   globalAddress(kAudioHardwarePropertyDefaultOutputDevice));

        for (auto pinned: {pinnedInput, pinnedOutput})
            if (pinned)
                listen(*pinned, globalAddress(kAudioDevicePropertyDeviceIsAlive));
    }

    ~MacWatcher() override
    {
        // Returns once no listener is running, so nothing calls a dead handler.
        for (auto& registration: registrations)
            AudioObjectRemovePropertyListener(
                registration.object, &registration.address, onChange, this);
    }

private:
    struct Registration
    {
        AudioObjectID object {};
        AudioObjectPropertyAddress address {};
    };

    void listen(AudioObjectID object, AudioObjectPropertyAddress address)
    {
        if (AudioObjectAddPropertyListener(object, &address, onChange, this)
            == noErr)
            registrations.push_back({object, address});
    }

    static OSStatus onChange(AudioObjectID object,
                             UInt32 count,
                             const AudioObjectPropertyAddress* addresses,
                             void* clientData)
    {
        auto* watcher = static_cast<MacWatcher*>(clientData);

        for (auto i = UInt32 {0}; i < count; ++i)
            watcher->handle(object, addresses[i].mSelector);

        return noErr;
    }

    void handle(AudioObjectID object, AudioObjectPropertySelector selector)
    {
        if (selector != kAudioDevicePropertyDeviceIsAlive)
        {
            handler(PlatformEvent::ReroutedNeedsReopen);
            return;
        }

        auto alive = UInt32 {1};
        auto size = static_cast<UInt32>(sizeof(alive));
        auto address = globalAddress(kAudioDevicePropertyDeviceIsAlive);

        auto status =
            AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &alive);

        if (status != noErr || alive == 0)
            handler(PlatformEvent::DeviceLost);
    }

    PlatformEventHandler handler;
    std::vector<Registration> registrations;
};
} // namespace

void selectDevices(AudioUnit unit, const StreamConfig& config)
{
    auto select = [unit](AudioObjectID device, AudioUnitElement element)
    {
        AudioUnitSetProperty(unit,
                             kAudioOutputUnitProperty_CurrentDevice,
                             kAudioUnitScope_Global,
                             element,
                             &device,
                             sizeof(device));
    };

    if (auto input = findPinnedDevice(config.input, true))
        select(*input, 1);

    if (auto output = findPinnedDevice(config.output, false))
        select(*output, 0);
}

OwningPointer<PlatformWatcher> watchPlatform(const StreamConfig& config,
                                             const PlatformEventHandler& handler)
{
    return EA::makeOwned<MacWatcher>(config, handler);
}

} // namespace MakeASound::VoiceIO
