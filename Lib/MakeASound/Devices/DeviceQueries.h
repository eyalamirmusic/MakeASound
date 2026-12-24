#pragma once

#include "../Common/Common.h"
#include "DeviceInfo.h"

#include <optional>
#include <string>

namespace MakeASound
{

struct NativeFormat
{
    int channels {};

    int sampleRate {};

    // Empty means sampleRate is the only answer available.
    Vector<int> sampleRates;
};

// iOS and the web only; nullopt where the backend's own query is safe to use.
std::optional<NativeFormat> getNativeFormat(bool input);

// Powers of two. Queried on macOS (by device name); elsewhere 64..2048.
Vector<int> getSupportedBlockSizes(const DeviceInfo& device);

// Empty where the platform will not say.
std::string getDefaultDeviceName(bool input);

// Latency past the stream's buffering, in frames at the running rate; 0 if unknown.
int getRouteLatency(const DeviceInfo& device, bool input);

// 0 where unavailable.
int getCurrentSampleRate(const DeviceInfo& device);
int getCurrentSampleRate(const EndpointId& endpoint);

} // namespace MakeASound
