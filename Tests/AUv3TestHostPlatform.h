#pragma once

#include <AudioToolbox/AudioComponent.h>

namespace AUv3Host
{
// kAudioComponentInstantiation_LoadInProcess on macOS; iOS has no such option,
// and a registered subclass loads in process there anyway. One TU per platform.
AudioComponentInstantiationOptions inProcessOption() noexcept;
} // namespace AUv3Host
