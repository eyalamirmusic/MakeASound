#pragma once

#include <CoreAudio/CoreAudio.h>

#include <optional>
#include <string>

namespace MakeASound
{

// macOS only (DeviceQueries.mm). The HAL device a DeviceInfo names, matched by
// name: DeviceInfo::id is a MakeASound registry slot, not an AudioObjectID.
std::optional<AudioObjectID> findCoreAudioDeviceByName(const std::string& name);

} // namespace MakeASound
