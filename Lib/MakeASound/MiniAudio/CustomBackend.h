#pragma once

#include <miniaudio.h>

#include "../Devices/DeviceInfo.h"

namespace MakeASound::MiniAudio
{

// The platform's own backend, handed to miniaudio as ma_backend_custom, and the
// Backend it answers as. Backend::Unknown, and nothing set, where there is none.
Backend getCustomBackend();
void setCustomBackend(ma_context_config& config);

} // namespace MakeASound::MiniAudio
