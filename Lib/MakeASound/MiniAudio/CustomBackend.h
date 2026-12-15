#pragma once

#include <miniaudio.h>

#include "../Devices/DeviceInfo.h"

namespace MakeASound::MiniAudio
{

// The platform's own backend, handed to miniaudio as ma_backend_custom, and the
// Backend it answers as. Backend::Unknown, and nothing set, where there is none.
Backend getCustomBackend();
void setCustomBackend(ma_context_config& config);

// Whether a stream's callback gets each of the backend's own periods, rather than
// the block size asked for, which miniaudio buffers them up to: an AudioWorklet's
// 128 frames are due within that one quantum, so four of them in the last one's
// time would miss it.
bool customBackendCallsBackPerPeriod();

} // namespace MakeASound::MiniAudio
