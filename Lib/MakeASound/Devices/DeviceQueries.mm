#include "DeviceQueries.h"
#include "CoreAudioDevices-macOS.h"
#include "AudioObjectProperties-macOS.h"

#include <eacp/Core/Apple/CFStrings.h>

#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <optional>
#include <string>
#include <vector>

namespace MakeASound
{

namespace
{
Vector<int> defaultBlockSizes()
{
    auto sizes = Vector<int>();

    for (auto size = 64; size <= 2048; size *= 2)
        sizes.add(size);

    return sizes;
}

std::vector<AudioObjectID> coreAudioDeviceIds()
{
    return getObjectPropertyArray<AudioObjectID>(kAudioObjectSystemObject,
                                                 kAudioHardwarePropertyDevices);
}

std::optional<std::string> coreAudioStringProperty(AudioObjectID id,
                                                   AudioObjectPropertySelector selector)
{
    auto value = CFStringRef {};

    if (getObjectProperty(id, selector, value) != noErr || value == nullptr)
        return std::nullopt;

    auto owned = eacp::CFRef<CFStringRef> {value};
    return eacp::Strings::toStdString(owned);
}

std::optional<AudioObjectID>
    findCoreAudioDeviceWith(AudioObjectPropertySelector selector,
                            const std::string& wanted)
{
    for (auto id: coreAudioDeviceIds())
    {
        auto found = coreAudioStringProperty(id, selector);

        if (found && *found == wanted)
            return id;
    }

    return std::nullopt;
}

std::optional<AudioObjectID> findCoreAudioDevice(const std::string& name)
{
    return findCoreAudioDeviceWith(kAudioDevicePropertyDeviceNameCFString, name);
}

Vector<int> queryFrameSizes(AudioObjectID id)
{
    auto ranges = getObjectPropertyArray<AudioValueRange>(
        id,
        kAudioDevicePropertyBufferFrameSizeRange,
        kAudioObjectPropertyScopeWildcard);

    if (ranges.empty())
        return {};

    auto sizes = Vector<int>();

    for (auto candidate = 8; candidate <= 4096; candidate *= 2)
    {
        for (auto& range: ranges)
        {
            auto cand = static_cast<double>(candidate);
            if (cand >= range.mMinimum && cand <= range.mMaximum)
            {
                sizes.add(candidate);
                break;
            }
        }
    }

    return sizes;
}

std::optional<AudioObjectID> defaultCoreAudioDevice(bool input)
{
    auto selector = input ? kAudioHardwarePropertyDefaultInputDevice
                          : kAudioHardwarePropertyDefaultOutputDevice;
    auto id = AudioObjectID {kAudioObjectUnknown};

    if (getObjectProperty(kAudioObjectSystemObject, selector, id) != noErr
        || id == kAudioObjectUnknown)
        return std::nullopt;

    return id;
}

UInt32 queryUInt32(AudioObjectID id,
                   AudioObjectPropertySelector selector,
                   AudioObjectPropertyScope scope)
{
    auto value = UInt32 {};
    return getObjectProperty(id, selector, value, scope) == noErr ? value : 0;
}

UInt32 queryStreamLatency(AudioObjectID id, AudioObjectPropertyScope scope)
{
    auto streams = getObjectPropertyArray<AudioStreamID>(
        id, kAudioDevicePropertyStreams, scope);

    if (streams.empty())
        return 0;

    return queryUInt32(streams.front(),
                       kAudioStreamPropertyLatency,
                       kAudioObjectPropertyScopeGlobal);
}

int queryNominalSampleRate(AudioObjectID id)
{
    auto rate = Float64 {};

    if (getObjectProperty(id, kAudioDevicePropertyNominalSampleRate, rate) != noErr
        || rate <= 0.0)
        return 0;

    return static_cast<int>(rate);
}
} // namespace

std::optional<AudioObjectID> findCoreAudioDeviceByName(const std::string& name)
{
    return findCoreAudioDevice(name);
}

Vector<int> getSupportedBlockSizes(const DeviceInfo& device)
{
    auto coreAudioId = findCoreAudioDevice(device.name);

    if (!coreAudioId)
        return defaultBlockSizes();

    auto sizes = queryFrameSizes(*coreAudioId);

    if (sizes.empty())
        return defaultBlockSizes();

    return sizes;
}

int getRouteLatency(const DeviceInfo& device, bool input)
{
    auto coreAudioId = findCoreAudioDevice(device.name);

    if (!coreAudioId)
        return 0;

    auto scope =
        input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput;

    auto latency = queryUInt32(*coreAudioId, kAudioDevicePropertyLatency, scope)
                   + queryUInt32(*coreAudioId,
                                 kAudioDevicePropertySafetyOffset,
                                 scope)
                   + queryStreamLatency(*coreAudioId, scope);

    return static_cast<int>(latency);
}

std::string getDefaultDeviceName(bool input)
{
    auto id = defaultCoreAudioDevice(input);

    if (!id)
        return {};

    auto name = coreAudioStringProperty(*id, kAudioDevicePropertyDeviceNameCFString);

    return name ? *name : std::string {};
}

int getCurrentSampleRate(const DeviceInfo& device)
{
    auto coreAudioId = findCoreAudioDevice(device.name);

    if (!coreAudioId)
        return 0;

    return queryNominalSampleRate(*coreAudioId);
}

int getCurrentSampleRate(const EndpointId& endpoint)
{
    if (endpoint.backend != Backend::CoreAudio)
        return 0;

    auto coreAudioId =
        findCoreAudioDeviceWith(kAudioDevicePropertyDeviceUID, endpoint.value);

    return coreAudioId ? queryNominalSampleRate(*coreAudioId) : 0;
}

std::optional<NativeFormat> getNativeFormat(bool /*input*/)
{
    return std::nullopt;
}

} // namespace MakeASound
