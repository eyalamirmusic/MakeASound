#pragma once

#include <CoreAudio/CoreAudio.h>

#include <vector>

namespace MakeASound
{

template <class T>
OSStatus getObjectProperty(
    AudioObjectID object,
    AudioObjectPropertySelector selector,
    T& out,
    AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal,
    AudioObjectPropertyElement element = kAudioObjectPropertyElementMain) noexcept
{
    auto address = AudioObjectPropertyAddress {selector, scope, element};
    auto size = static_cast<UInt32>(sizeof(T));
    return AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &out);
}

// Empty when the object doesn't have the property or fails to read it. Allocates.
template <class T>
std::vector<T> getObjectPropertyArray(
    AudioObjectID object,
    AudioObjectPropertySelector selector,
    AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal,
    AudioObjectPropertyElement element = kAudioObjectPropertyElementMain)
{
    auto address = AudioObjectPropertyAddress {selector, scope, element};
    auto size = UInt32 {0};

    if (AudioObjectGetPropertyDataSize(object, &address, 0, nullptr, &size) != noErr
        || size == 0)
        return {};

    auto values = std::vector<T>(size / sizeof(T));

    if (AudioObjectGetPropertyData(
            object, &address, 0, nullptr, &size, values.data())
        != noErr)
        return {};

    values.resize(size / sizeof(T));
    return values;
}

} // namespace MakeASound
