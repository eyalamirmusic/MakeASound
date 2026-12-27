#include "ASIODeviceManager.h"

#include "../Common/Clock.h"
#include "../Devices/AudioSession.h"
#include "../Devices/StandardSampleRates.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace MakeASound::ASIO
{
namespace
{
using eacp::Threads::ScopedLock;

constexpr auto provisionalChannels = 2;
constexpr auto usualSampleRate = 48000;

void setChannels(DeviceInfo& info, int inputs, int outputs)
{
    info.inputChannels = inputs;
    info.outputChannels = outputs;
    info.duplexChannels = std::min(inputs, outputs);
}

DeviceInfo makeProvisionalInfo(int id, const std::string& name)
{
    auto info = DeviceInfo {};
    info.id = id;
    info.name = name;
    info.backend = Backend::ASIO;
    info.preferredSampleRate = usualSampleRate;
    info.currentSampleRate = usualSampleRate;
    setChannels(info, provisionalChannels, provisionalChannels);

    for (auto rate: standardSampleRates)
        info.sampleRates.add(rate);

    return info;
}

bool isSameShape(const DeviceInfo& a, const DeviceInfo& b)
{
    return a.inputChannels == b.inputChannels && a.outputChannels == b.outputChannels
           && a.sampleRates == b.sampleRates
           && a.currentSampleRate == b.currentSampleRate;
}

ChannelRange getRange(const std::optional<StreamParameters>& params)
{
    if (!params.has_value())
        return {};

    return {.first = params->firstChannel, .count = params->nChannels};
}

std::int64_t toUs(const eacp::Time::MS& duration)
{
    return duration.count * 1000;
}

bool mayPass(Error error)
{
    return error != Error::NoError && error != Error::NO_DEVICES_FOUND
           && error != Error::INVALID_PARAMETER && error != Error::NOT_SUPPORTED;
}
} // namespace

DeviceManager::DeviceManager(DriverLister listerToUse,
                             DriverFactory factoryToUse,
                             const RecoveryTimings& timingsToUse)
    : lister(std::move(listerToUse))
    , timings(timingsToUse)
    , host(std::move(factoryToUse))
{
}

DeviceManager::~DeviceManager()
{
    shouldRun = false;

    {
        auto lock = ScopedLock(recoveryMutex);
        recoveryQuit = true;
    }

    recoveryCv.notifyAll();
    recoveryThread.join();

    stop();
}

bool DeviceManager::handles(Backend backendToUse) const
{
    return backendToUse == Backend::ASIO;
}

const Vector<Backend>& DeviceManager::getAvailableBackends()
{
    if (!backendsProbed)
    {
        if (!lister().empty())
            availableBackends.add(Backend::ASIO);

        backendsProbed = true;
    }

    return availableBackends;
}

Backend DeviceManager::getBackend() const
{
    return Backend::ASIO;
}

Error DeviceManager::setBackend(Backend backendToUse)
{
    if (!handles(backendToUse))
        return Error::NOT_SUPPORTED;

    stop();
    lastError = Error::NoError;

    return Error::NoError;
}

void DeviceManager::refreshDrivers()
{
    auto entries = lister();
    auto lock = ScopedLock(driversMutex);

    for (auto& driver: drivers)
        driver.installed = false;

    for (auto& entry: entries)
    {
        auto index = drivers.getIndexIf([&](const KnownDriver& driver)
                                        { return driver.entry.name == entry.name; });

        if (index < 0)
        {
            index = drivers.size();
            drivers.add(
                KnownDriver {.info = makeProvisionalInfo(index, entry.name)});
        }

        drivers[index].entry = entry;
        drivers[index].installed = true;
    }
}

Vector<DeviceInfo> DeviceManager::getDevices()
{
    refreshDrivers();

    auto devices = Vector<DeviceInfo> {};

    {
        auto lock = ScopedLock(driversMutex);

        for (auto& driver: drivers)
            if (driver.installed)
                devices.add(driver.info);
    }

    auto preferred = devices.getIndexIf([](const DeviceInfo& device)
                                        { return device.duplexChannels > 0; });

    if (!devices.empty())
    {
        auto& device = devices[std::max(preferred, 0)];
        device.isDefaultInput = device.hasChannels(true);
        device.isDefaultOutput = device.hasChannels(false);
    }

    return devices;
}

DeviceInfo DeviceManager::getDefaultDevice(bool input)
{
    for (auto& device: getDevices())
        if (input ? device.isDefaultInput : device.isDefaultOutput)
            return device;

    return {};
}

DeviceInfo DeviceManager::getDefaultInputDevice()
{
    return getDefaultDevice(true);
}

DeviceInfo DeviceManager::getDefaultOutputDevice()
{
    return getDefaultDevice(false);
}

std::optional<DriverEntry> DeviceManager::findDriver(const DeviceInfo& device)
{
    refreshDrivers();
    auto lock = ScopedLock(driversMutex);

    auto isKnown = device.backend == Backend::ASIO && device.id >= 0
                   && device.id < drivers.size() && drivers[device.id].installed;

    if (!isKnown)
        return std::nullopt;

    return drivers[device.id].entry;
}

bool DeviceManager::updateDriver(int id,
                                 const DriverCapabilities& capabilities,
                                 int rate)
{
    auto lock = ScopedLock(driversMutex);
    auto& known = drivers[id].info;
    auto info = known;

    setChannels(info, capabilities.inputs.size(), capabilities.outputs.size());
    info.sampleRates = capabilities.sampleRates;
    drivers[id].blockSizes = getSupportedBlockSizes(capabilities.bufferSizes);

    if (rate > 0)
    {
        info.currentSampleRate = rate;
        info.preferredSampleRate = rate;
        info.sampleRates.addIfNotThere(rate);
        info.sampleRates.sort();
    }

    return !isSameShape(std::exchange(known, info), info);
}

Error DeviceManager::start(const StreamConfig& configToUse)
{
    auto devicesChanged = false;
    auto error = Error::NoError;

    {
        auto lock = ScopedLock(streamMutex);

        closeLocked();
        controlPanelMissing = false;
        config = configToUse;
        preferredBlockSize = 0;
        retryDelayUs = toUs(timings.shortestRetry);
        nextReopenUs = 0;
        shouldRun = true;

        error = openLocked(devicesChanged);

        if (error != Error::NoError)
            closeLocked();

        lastError = error;

        if (error == Error::NoError)
        {
            phase = Phase::Running;
        }
        else if (autoRecover && mayPass(error))
        {
            phase = Phase::Reopening;
            scheduleReopenLocked();
        }
        else
        {
            shouldRun = false;
        }

        if (shouldRun)
            wakeWatcher();
    }

    if (devicesChanged)
        notify(DeviceNotification::DevicesChanged);

    return error;
}

Error DeviceManager::openLocked(bool& devicesChanged)
{
    if (!config.input.has_value() && !config.output.has_value())
        return Error::NO_DEVICES_FOUND;

    auto& device =
        config.output.has_value() ? config.output->device : config.input->device;

    if (config.input.has_value() && config.input->device.id != device.id)
        return Error::INVALID_PARAMETER;

    auto entry = findDriver(device);

    if (!entry.has_value())
        return Error::INVALID_DEVICE;

    if (!stream.claim())
        return Error::INVALID_USE;

    if (auto status = host.load(*entry); !status.ok())
        return status.error;

    auto [status, capabilities] = host.getCapabilities();

    if (!status.ok())
        return status.error;

    if (!shouldRun)
        return Error::INVALID_USE;

    auto preferred = capabilities.bufferSizes.preferred;

    if (preferredBlockSize > 0 && preferred != preferredBlockSize)
        config.maxBlockSize = preferred;

    auto request = StreamRequest {.inputs = getRange(config.input),
                                  .outputs = getRange(config.output),
                                  .sampleRate = config.sampleRate,
                                  .blockSize = config.maxBlockSize};

    auto error = host.withDriver(
        [&](IASIO& driver)
        {
            auto opened = stream.open(driver, capabilities, request);

            // The sizes can depend on the rate, which open() may have changed.
            readBufferSizes(driver, capabilities.bufferSizes);
            return opened == Error::NoError ? stream.start(driver) : opened;
        });

    preferredBlockSize = capabilities.bufferSizes.preferred;

    auto rate = stream.getSampleRate();

    if (rate <= 0)
        rate = static_cast<int>(std::lround(capabilities.currentSampleRate));

    devicesChanged = updateDriver(device.id, capabilities, rate);

    if (error != Error::NoError)
        return error;

    config.sampleRate = stream.getSampleRate();
    config.maxBlockSize = stream.getBlockSize();
    openedUs = steadyNowUs();
    requestsSettling = false;

    holdSession();
    sessionHeld = true;

    return Error::NoError;
}

void DeviceManager::stop()
{
    shouldRun = false;

    auto lock = ScopedLock(streamMutex);
    shouldRun = false;
    closeLocked();
}

void DeviceManager::closeLocked()
{
    phase = Phase::Closed;

    host.withDriver(
        [&](IASIO& driver)
        {
            stream.close(driver);
            return Error::NoError;
        });

    host.unload();
    stream.release();

    if (std::exchange(sessionHeld, false))
        releaseSession();
}

void DeviceManager::wakeWatcher()
{
    auto lock = ScopedLock(recoveryMutex);

    if (!recoveryThread.isJoinable())
    {
        try
        {
            recoveryThread.start([this] { watch(); });
        }
        catch (...)
        {
            return;
        }
    }

    recoveryCv.notifyOne();
}

void DeviceManager::watch()
{
    auto lock = ScopedLock(recoveryMutex);

    while (true)
    {
        recoveryCv.wait(lock, [this] { return recoveryQuit || shouldRun; });
        recoveryCv.waitFor(
            lock, timings.watchInterval, [this] { return recoveryQuit; });

        if (recoveryQuit)
            return;

        lock.unlock();

        if (auto notification = checkStream())
            notify(*notification);

        reopenIfDue();

        lock.lock();
    }
}

std::optional<DeviceNotification> DeviceManager::checkStream()
{
    auto lock = ScopedLock(streamMutex);
    auto isOpen = phase == Phase::Running || phase == Phase::Confirming;

    if (!shouldRun || !isOpen)
        return std::nullopt;

    if (serveRequestsLocked() || isStarvedLocked())
        return loseStreamLocked();

    if (phase == Phase::Confirming && stream.getLastCallbackUs() > 0)
    {
        phase = Phase::Running;
        return DeviceNotification::Started;
    }

    if (steadyNowUs() - openedUs > toUs(timings.longestRetry))
        retryDelayUs = toUs(timings.shortestRetry);

    return std::nullopt;
}

bool DeviceManager::serveRequestsLocked()
{
    auto& requests = stream.getRequests();

    if (!requests.any())
        return false;

    if (!std::exchange(requestsSettling, true))
        return false;

    requestsSettling = false;

    if (requests.latenciesChanged.exchange(false))
        host.withDriver(
            [&](IASIO& driver)
            {
                stream.readLatency(driver);
                return Error::NoError;
            });

    auto reset = requests.reset.exchange(false);
    auto resized = requests.bufferSizeChange.exchange(false);
    auto rateReported = requests.sampleRateChange.exchange(false);

    if (!reset && !resized && !rateReported)
        return false;

    auto rateMoved = adoptDriverRateLocked();

    if (auto size = requests.blockSize.exchange(0); resized && size > 0)
        config.maxBlockSize = size;

    return reset || resized || rateMoved;
}

bool DeviceManager::adoptDriverRateLocked()
{
    auto rate = 0;

    host.withDriver(
        [&](IASIO& driver)
        {
            rate = static_cast<int>(std::lround(readCurrentSampleRate(driver)));
            return Error::NoError;
        });

    if (rate <= 0 || rate == stream.getSampleRate())
        return false;

    config.sampleRate = rate;
    return true;
}

bool DeviceManager::isStarvedLocked() const
{
    if (!autoRecover)
        return false;

    auto last = stream.getLastCallbackUs();
    auto timeoutUs = toUs(timings.starvationTimeout);

    if (last == 0 && phase == Phase::Confirming)
    {
        last = openedUs;
        timeoutUs += retryDelayUs;
    }

    return last > 0 && steadyNowUs() - last > timeoutUs;
}

std::optional<DeviceNotification> DeviceManager::loseStreamLocked()
{
    auto wasRunning = phase == Phase::Running;

    if (autoRecover)
    {
        phase = Phase::Reopening;
    }
    else
    {
        shouldRun = false;
        closeLocked();
    }

    if (!wasRunning)
        return std::nullopt;

    return DeviceNotification::Stopped;
}

void DeviceManager::scheduleReopenLocked()
{
    nextReopenUs = steadyNowUs() + retryDelayUs;
    retryDelayUs = std::min(retryDelayUs * 2, toUs(timings.longestRetry));
}

void DeviceManager::reopenIfDue()
{
    auto devicesChanged = false;

    {
        auto lock = ScopedLock(streamMutex);

        if (!shouldRun || phase != Phase::Reopening)
            return;

        if (!autoRecover)
        {
            shouldRun = false;
            closeLocked();
            return;
        }

        if (steadyNowUs() < nextReopenUs)
            return;

        closeLocked();
        stream.markDirty();

        auto error = openLocked(devicesChanged);

        if (error != Error::NoError)
            closeLocked();

        if (shouldRun)
            lastError = error;

        phase = error == Error::NoError ? Phase::Confirming : Phase::Reopening;
        scheduleReopenLocked();
    }

    if (devicesChanged)
        notify(DeviceNotification::DevicesChanged);
}

bool DeviceManager::isRunning() const
{
    return phase == Phase::Running;
}

Error DeviceManager::getLastError() const
{
    return lastError;
}

int DeviceManager::getStreamLatency() const
{
    return stream.getLatency();
}

int DeviceManager::getStreamSampleRate() const
{
    return stream.getSampleRate();
}

int DeviceManager::getStreamBlockSize() const
{
    return stream.getBlockSize();
}

Vector<int> DeviceManager::getBlockSizes(const DeviceInfo& device)
{
    {
        auto lock = ScopedLock(driversMutex);

        if (device.backend == Backend::ASIO && device.id >= 0
            && device.id < drivers.size() && !drivers[device.id].blockSizes.empty())
            return drivers[device.id].blockSizes;
    }

    return DeviceBackend::getBlockSizes(device);
}

bool DeviceManager::hasControlPanel() const
{
    return isRunning() && !controlPanelMissing;
}

Error DeviceManager::openControlPanel()
{
    if (!hasControlPanel())
        return Error::NOT_SUPPORTED;

    if (controlPanelOpen.exchange(true))
        return Error::NoError;

    auto showPanel = [this]
    {
        host.withDriver(
            [this](IASIO& driver)
            {
                if (driver.controlPanel() == ASE_NotPresent)
                    controlPanelMissing = true;

                return Error::NoError;
            });

        controlPanelOpen = false;
    };

    try
    {
        controlPanelThread.start(showPanel);
    }
    catch (...)
    {
        controlPanelOpen = false;
        return Error::THREAD_ERROR;
    }

    return Error::NoError;
}

const DriverRequests& DeviceManager::getDriverRequests() const noexcept
{
    return stream.getRequests();
}

} // namespace MakeASound::ASIO
