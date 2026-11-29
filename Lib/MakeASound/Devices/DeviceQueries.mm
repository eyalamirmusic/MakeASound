#include "DeviceQueries.h"
#include "CoreAudioDevices-macOS.h"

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
    auto address = AudioObjectPropertyAddress {
        kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain};

    auto byteSize = UInt32 {};
    auto err = AudioObjectGetPropertyDataSize(
        kAudioObjectSystemObject, &address, 0, nullptr, &byteSize);

    if (err != noErr || byteSize == 0)
        return {};

    auto ids = std::vector<AudioObjectID>(byteSize / sizeof(AudioObjectID));
    err = AudioObjectGetPropertyData(
        kAudioObjectSystemObject, &address, 0, nullptr, &byteSize, ids.data());

    if (err != noErr)
        return {};

    return ids;
}

std::optional<std::string> coreAudioStringProperty(AudioObjectID id,
                                                   AudioObjectPropertySelector selector)
{
    auto address = AudioObjectPropertyAddress {
        selector,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain};

    auto value = CFStringRef {};
    auto byteSize = static_cast<UInt32>(sizeof(value));
    auto err =
        AudioObjectGetPropertyData(id, &address, 0, nullptr, &byteSize, &value);

    if (err != noErr || value == nullptr)
        return std::nullopt;

    auto length = CFStringGetLength(value);
    auto maxBytes =
        CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8) + 1;
    auto buffer = std::vector<char>(static_cast<std::size_t>(maxBytes), '\0');

    auto ok =
        CFStringGetCString(value, buffer.data(), maxBytes, kCFStringEncodingUTF8);
    CFRelease(value);

    if (!ok)
        return std::nullopt;

    return std::string {buffer.data()};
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
    auto address = AudioObjectPropertyAddress {
        kAudioDevicePropertyBufferFrameSizeRange,
        kAudioObjectPropertyScopeWildcard,
        kAudioObjectPropertyElementMain};

    auto byteSize = UInt32 {};
    auto err = AudioObjectGetPropertyDataSize(id, &address, 0, nullptr, &byteSize);

    if (err != noErr || byteSize == 0)
        return {};

    auto ranges = std::vector<AudioValueRange>(byteSize / sizeof(AudioValueRange));

    err = AudioObjectGetPropertyData(
        id, &address, 0, nullptr, &byteSize, ranges.data());

    if (err != noErr)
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
    auto address = AudioObjectPropertyAddress {
        input ? kAudioHardwarePropertyDefaultInputDevice
              : kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain};

    auto id = AudioObjectID {kAudioObjectUnknown};
    auto byteSize = static_cast<UInt32>(sizeof(id));
    auto err = AudioObjectGetPropertyData(
        kAudioObjectSystemObject, &address, 0, nullptr, &byteSize, &id);

    if (err != noErr || id == kAudioObjectUnknown)
        return std::nullopt;

    return id;
}

UInt32 queryUInt32(AudioObjectID id,
                   AudioObjectPropertySelector selector,
                   AudioObjectPropertyScope scope)
{
    auto address =
        AudioObjectPropertyAddress {selector, scope, kAudioObjectPropertyElementMain};

    auto value = UInt32 {};
    auto byteSize = static_cast<UInt32>(sizeof(value));
    auto err = AudioObjectGetPropertyData(id, &address, 0, nullptr, &byteSize, &value);

    return err == noErr ? value : 0;
}

// The stream's own latency, on top of the device's: the HAL keeps them apart and an
// app that reports only one is short by the other.
UInt32 queryStreamLatency(AudioObjectID id, AudioObjectPropertyScope scope)
{
    auto address = AudioObjectPropertyAddress {
        kAudioDevicePropertyStreams, scope, kAudioObjectPropertyElementMain};

    auto byteSize = UInt32 {};

    if (AudioObjectGetPropertyDataSize(id, &address, 0, nullptr, &byteSize) != noErr
        || byteSize < sizeof(AudioStreamID))
        return 0;

    auto streams = std::vector<AudioStreamID>(byteSize / sizeof(AudioStreamID));

    if (AudioObjectGetPropertyData(
            id, &address, 0, nullptr, &byteSize, streams.data())
        != noErr)
        return 0;

    return queryUInt32(streams.front(),
                       kAudioStreamPropertyLatency,
                       kAudioObjectPropertyScopeGlobal);
}

int queryNominalSampleRate(AudioObjectID id)
{
    auto address = AudioObjectPropertyAddress {
        kAudioDevicePropertyNominalSampleRate,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain};

    auto rate = Float64 {};
    auto byteSize = static_cast<UInt32>(sizeof(rate));
    auto err = AudioObjectGetPropertyData(id, &address, 0, nullptr, &byteSize, &rate);

    if (err != noErr || rate <= 0.0)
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
