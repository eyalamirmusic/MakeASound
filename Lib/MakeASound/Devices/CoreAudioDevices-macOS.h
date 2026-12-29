#pragma once

#include <CoreAudio/CoreAudio.h>

#include <optional>
#include <string>

namespace MakeASound
{

// Matched by name: DeviceInfo::id is a registry slot, not an AudioObjectID.
std::optional<AudioObjectID> findCoreAudioDeviceByName(const std::string& name);

} // namespace MakeASound
