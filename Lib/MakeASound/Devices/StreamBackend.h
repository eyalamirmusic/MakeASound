#pragma once

#include "AudioSession.h"
#include "DeviceInfo.h"

#include <atomic>

namespace MakeASound
{

// What DeviceManager needs from whatever runs its stream. Internal: no public
// header includes this.
//
// miniaudio is the backend for everything, and also owns enumeration and the
// notification queue. A backend that only runs streams for a special case (voice
// processing on Apple) implements this alone; a full native backend would add
// enumeration beside it.
class StreamBackend
{
public:
    virtual ~StreamBackend() = default;

    // On failure nothing is left running. A backend that recovers on its own keeps
    // retrying a config that names a device, as long as autoRecover is set.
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
};

} // namespace MakeASound
