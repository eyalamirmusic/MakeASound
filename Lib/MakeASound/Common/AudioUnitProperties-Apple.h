#pragma once

#include <AudioToolbox/AudioToolbox.h>

#include <vector>

namespace MakeASound
{

template <class T>
OSStatus getProperty(AudioUnit unit,
                     AudioUnitPropertyID property,
                     T& out,
                     AudioUnitScope scope = kAudioUnitScope_Global,
                     AudioUnitElement element = 0) noexcept
{
    auto size = static_cast<UInt32>(sizeof(T));
    return AudioUnitGetProperty(unit, property, scope, element, &out, &size);
}

template <class T>
OSStatus setProperty(AudioUnit unit,
                     AudioUnitPropertyID property,
                     const T& value,
                     AudioUnitScope scope = kAudioUnitScope_Global,
                     AudioUnitElement element = 0) noexcept
{
    return AudioUnitSetProperty(
        unit, property, scope, element, &value, static_cast<UInt32>(sizeof(T)));
}

// Zero when the unit doesn't have the property.
inline UInt32 propertySize(AudioUnit unit,
                           AudioUnitPropertyID property,
                           AudioUnitScope scope = kAudioUnitScope_Global,
                           AudioUnitElement element = 0) noexcept
{
    auto size = UInt32 {0};
    auto writable = Boolean {0};

    // A writable flag to fill in all the same: not every unit checks for null.
    if (AudioUnitGetPropertyInfo(unit, property, scope, element, &size, &writable)
        != noErr)
        return 0;

    return size;
}

// Empty when the unit doesn't have the property or fails to read it. Allocates.
template <class T>
std::vector<T> getPropertyArray(AudioUnit unit,
                                AudioUnitPropertyID property,
                                AudioUnitScope scope = kAudioUnitScope_Global,
                                AudioUnitElement element = 0)
{
    auto size = propertySize(unit, property, scope, element);

    if (size == 0)
        return {};

    auto values = std::vector<T>(size / sizeof(T));

    if (AudioUnitGetProperty(unit, property, scope, element, values.data(), &size)
        != noErr)
        return {};

    values.resize(size / sizeof(T));
    return values;
}

} // namespace MakeASound
