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

// AudioObjectIDs are not DeviceInfo::id (a MiniAudio-assigned index), so we match on
// the device name — which MiniAudio also reads from
// kAudioDevicePropertyDeviceNameCFString, so the match is exact.
std::optional<AudioObjectID> findCoreAudioDevice(const std::string& name)
{
    for (auto id: coreAudioDeviceIds())
    {
        auto deviceName =
            coreAudioStringProperty(id, kAudioDevicePropertyDeviceNameCFString);
        if (deviceName && *deviceName == name)
            return id;
    }

    return std::nullopt;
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

// The stream's own latency, on top of the device's: the HAL keeps them apart and an
// app that reports only one is short by the other.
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

std::optional<NativeFormat> getNativeFormat(bool /*input*/)
{
    // The HAL describes every device on its own; the backend's per-device query is
    // the same set of property reads and costs nothing extra.
    return std::nullopt;
}

} // namespace MakeASound
