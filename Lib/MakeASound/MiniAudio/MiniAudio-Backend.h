#pragma once

#include <miniaudio.h>

#include "../Common/Common.h"
#include "../Devices/DeviceInfo.h"
#include "../Devices/AudioSession.h"

#include <span>
#include <string>

namespace MakeASound::MiniAudio
{

Error getError(ma_result result);
DeviceNotification getNotification(ma_device_notification_type type);

Backend getBackend(ma_backend backend);

// Unknown and out-of-range values map to ma_backend_null.
ma_backend getMaBackend(Backend backend);

// Empty means miniaudio's own order; a custom backend goes ahead of it.
Vector<ma_backend> getDefaultBackendOrder(Backend custom);

// Initialises each compiled-in backend once; excludes ma_backend_null.
Vector<Backend> probeAvailableBackends();

// An entry with sampleRate 0 (any rate) yields every standard rate.
Vector<int> collectSampleRates(const ma_device_info& info);

// The widest native-format entry; channels 0 (any count) counts as stereo.
int collectChannelCount(const ma_device_info& info);

int pickPreferredSampleRate(const Vector<int>& rates);

struct Endpoint
{
    EndpointInfo info;
    ma_device_id deviceId {};
};

// Empty where the backend only names its default device.
std::string getEndpointValue(ma_backend backend, const ma_device_id& id);

Vector<Endpoint> collectEndpoints(ma_backend backend,
                                  std::span<const ma_device_info> playback,
                                  std::span<const ma_device_info> capture);

SampleFormat getSampleFormat(ma_format format);

// The first entry a shared stream can use.
EndpointFormat collectEndpointFormat(const ma_device_info& info);

} // namespace MakeASound::MiniAudio
