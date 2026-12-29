#pragma once

#include "DriverHost.h"
#include "DriverStream.h"

#include "../Devices/DeviceBackend.h"

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Utils/Time.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>

namespace MakeASound::ASIO
{

using DriverLister = std::function<Vector<DriverEntry>()>;

struct RecoveryTimings
{
    // Also how long a burst of requests has to finish.
    eacp::Time::MS watchInterval {50};
    eacp::Time::MS starvationTimeout {1000};

    // The wait after a reopen, doubled every time until a stream holds.
    eacp::Time::MS shortestRetry {250};
    eacp::Time::MS longestRetry {4000};
};

// The installed drivers as devices, each one both input and output. Only start()
// and recovery load a driver, and stop() unloads it.
class DeviceManager final : public DeviceBackend
{
public:
    explicit DeviceManager(DriverLister listerToUse = getInstalledDrivers,
                           DriverFactory factoryToUse = createInstalledDriver,
                           const RecoveryTimings& timingsToUse = {});
    ~DeviceManager() override;

    bool handles(Backend backendToUse) const override;

    // Empty with no driver installed.
    const Vector<Backend>& getAvailableBackends() override;
    Backend getBackend() const override;
    Error setBackend(Backend backendToUse) override;

    // A driver never opened reports provisional channels and rates.
    Vector<DeviceInfo> getDevices() override;

    // One driver for both, so that a default duplex config can open.
    DeviceInfo getDefaultInputDevice() override;
    DeviceInfo getDefaultOutputDevice() override;

    // Both sides must name one driver. Waits for the driver with no timeout. After a
    // failure that may pass, recovery keeps retrying until stop().
    Error start(const StreamConfig& configToUse) override;
    void stop() override;

    bool isRunning() const override;
    Error getLastError() const override;

    int getStreamLatency() const override;
    int getStreamSampleRate() const override;
    int getStreamBlockSize() const override;

    // What the driver allowed at its last open.
    Vector<int> getBlockSizes(const DeviceInfo& device) override;

    bool hasControlPanel() const override;
    Error openControlPanel() override;

    const DriverRequests& getDriverRequests() const noexcept;

private:
    // Its index is the device id.
    struct KnownDriver
    {
        DriverEntry entry {};
        DeviceInfo info;
        bool installed = false;
        Vector<int> blockSizes {};
    };

    enum class Phase
    {
        Closed,
        Running,

        // Lost: the watcher reopens it at nextReopenUs.
        Reopening,

        // Reopened, but the driver has not called back yet.
        Confirming
    };

    void refreshDrivers();
    DeviceInfo getDefaultDevice(bool input);
    std::optional<DriverEntry> findDriver(const DeviceInfo& device);
    bool updateDriver(int id, const DriverCapabilities& capabilities, int rate);

    // The *Locked ones assume streamMutex is already held.
    Error openLocked(bool& devicesChanged);
    void closeLocked();

    // The recovery thread's.
    void wakeWatcher();
    void watch();
    std::optional<DeviceNotification> checkStream();
    void reopenIfDue();

    // Whether what the driver asked for takes a reopen.
    bool serveRequestsLocked();
    bool adoptDriverRateLocked();
    std::optional<DeviceNotification> loseStreamLocked();
    bool isStarvedLocked() const;
    void scheduleReopenLocked();

    DriverLister lister;
    RecoveryTimings timings;

    eacp::Threads::Mutex driversMutex;
    Vector<KnownDriver> drivers;

    Vector<Backend> availableBackends;
    bool backendsProbed = false;

    // Taken before driversMutex, and never held while notifying.
    eacp::Threads::Mutex streamMutex;
    StreamConfig config;
    bool sessionHeld = false;

    // Written with streamMutex held.
    std::atomic<Phase> phase {Phase::Closed};
    std::atomic<Error> lastError {Error::NoError};

    // What the driver preferred when last opened; 0 before a start().
    int preferredBlockSize = 0;

    bool requestsSettling = false;
    std::int64_t openedUs = 0;
    std::int64_t nextReopenUs = 0;
    std::int64_t retryDelayUs = 0;

    // Cleared before streamMutex is taken, so a reopen under way gives up.
    std::atomic<bool> shouldRun {false};

    DriverStream stream {callback};
    DriverHost host;

    // Never held while taking streamMutex.
    eacp::Threads::Mutex recoveryMutex;
    eacp::Threads::ConditionVariable recoveryCv;
    bool recoveryQuit = false;
    eacp::Threads::Thread recoveryThread {
        eacp::Threads::ThreadOptions {.name = "MakeASound ASIO recovery"}};

    // Set by the driver's answer to controlPanel(), until the next start().
    std::atomic<bool> controlPanelMissing {false};

    // Waits on the driver thread for as long as a modal control panel is open.
    std::atomic<bool> controlPanelOpen {false};
    eacp::Threads::Thread controlPanelThread {
        eacp::Threads::ThreadOptions {.name = "MakeASound ASIO control panel"}};
};

} // namespace MakeASound::ASIO
