#pragma once

#include "../../Common/Common.h"
#include "../../Devices/DeviceInfo.h"

#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/Instant.h>

namespace MakeASound::Standalone
{

// Lists devices off the message thread. Message thread only; destruction waits
// for a scan under way and drops its result.
class DeviceScanner
{
public:
    using Scan = std::function<Vector<DeviceInfo>()>;
    using Deliver = std::function<void(Vector<DeviceInfo>)>;

    // scan runs on the scanner's thread, or inside request() on the web; deliver
    // runs on the message thread.
    DeviceScanner(Scan scanToUse, Deliver deliverToUse);

    // Does nothing during a scan, nor for four times as long as the last one took.
    void request();

    // The result of a scan already requested is not delivered.
    void dropPending();

private:
    void deliverSafely(Vector<DeviceInfo> devices) const;

    Scan scan;
    Deliver deliver;
    int generation = 0;
    eacp::Time::Instant restingUntil;

    eacp::Threads::ThreadPool worker {
        {.threadCount = 1, .thread = {.name = "Device Scan"}}};
};

} // namespace MakeASound::Standalone
