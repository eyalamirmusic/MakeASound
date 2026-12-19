#pragma once

#include <miniaudio.h>

#include "../Devices/DeviceInfo.h"

namespace MakeASound::MiniAudio
{

// Backend::Unknown where the platform has no custom backend.
Backend getCustomBackend();
void setCustomBackend(ma_context_config& config);

// True when the callback gets each backend period, not the requested block size.
bool customBackendCallsBackPerPeriod();

} // namespace MakeASound::MiniAudio
