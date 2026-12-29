#include "DeviceScanner.h"
#include "ScopedDeviceEnumeration.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Utils/Logging.h>
#include <eacp/Core/Utils/Time.h>

#include <exception>
#include <memory>

namespace MakeASound::Standalone
{
namespace Time = eacp::Time;

namespace
{
constexpr auto restPerScanTime = 4;

struct ScanResult
{
    Vector<DeviceInfo> devices;
    Time::Instant restingUntil;
};

bool canScanOffMessageThread()
{
    return !eacp::Platform::isWeb() && eacp::Platform::hasThreads();
}

ScanResult runScan(const DeviceScanner::Scan& scan)
{
    auto enumeration = ScopedDeviceEnumeration {};
    auto started = Time::Instant::now();
    auto devices = scan();
    auto finished = Time::Instant::now();
    auto rest = (finished - started).count * restPerScanTime;

    return {std::move(devices), {finished.nanoseconds + rest}};
}
} // namespace

DeviceScanner::DeviceScanner(Scan scanToUse, Deliver deliverToUse)
    : scan(std::move(scanToUse))
    , deliver(std::move(deliverToUse))
{
}

void DeviceScanner::request()
{
    if (!canScanOffMessageThread())
    {
        deliver(scan());
        return;
    }

    if (!worker.isIdle() || Time::Instant::now() < restingUntil)
        return;

    auto result = std::make_shared<ScanResult>();

    worker.submit({.work = [this, result] { *result = runScan(scan); },
                   .onMainThread =
                       [this, result, requested = generation]
                   {
                       restingUntil = result->restingUntil;

                       if (requested == generation)
                           deliverSafely(std::move(result->devices));
                   }});
}

void DeviceScanner::dropPending()
{
    ++generation;
}

void DeviceScanner::deliverSafely(Vector<DeviceInfo> devices) const
{
    try
    {
        deliver(std::move(devices));
    }
    catch (const std::exception& e)
    {
        eacp::LOG("DeviceScanner: delivery threw: ", e.what());
    }
    catch (...)
    {
        eacp::LOG("DeviceScanner: delivery threw an unknown exception");
    }
}

} // namespace MakeASound::Standalone
