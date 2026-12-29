#pragma once

#include "AudioSession.h"
#include "DeviceInfo.h"

#include <atomic>

namespace MakeASound
{

// Internal: what DeviceManager needs from whatever runs its stream. See README.md.
class StreamBackend
{
public:
    virtual ~StreamBackend() = default;

    // On failure nothing is left running.
    virtual Error start(const StreamConfig& configToUse) = 0;
    virtual void stop() = 0;

    virtual bool isRunning() const = 0;
    virtual Error getLastError() const = 0;

    virtual int getStreamLatency() const = 0;
    virtual int getStreamSampleRate() const = 0;
    virtual int getStreamBlockSize() const = 0;

    Callback callback;

    // Applied by every open, recovery's included.
    SessionConfig sessionConfig;

    std::atomic<bool> autoRecover {true};

    // Set before the first start. Called from any thread, the audio thread included.
    NotificationCallback notify = [](DeviceNotification) {};
};

} // namespace MakeASound
