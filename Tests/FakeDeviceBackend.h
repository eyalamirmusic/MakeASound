#pragma once

#include <MakeASound/MakeASound.h>
#include <MakeASound/Devices/DeviceBackend.h>

#include <string>
#include <utility>

namespace MakeASound
{
struct DeviceBackendTestAccess
{
    static DeviceManager make(EA::OwnedVector<DeviceBackend>&& backends)
    {
        return DeviceManager(std::move(backends));
    }

    // For a manager a host built itself, before it starts a stream.
    static void replace(DeviceManager& manager,
                        EA::OwnedVector<DeviceBackend>&& backends)
    {
        manager.stop();
        manager.deviceBackends = std::move(backends);
        manager.activeBackend = &manager.pickDeviceBackend(Backend::Unknown);
    }
};
} // namespace MakeASound

namespace FakeDevices
{
using namespace MakeASound;

// A scripted device system: no real device is touched.
struct FakeBackend final : DeviceBackend
{
    FakeBackend(Backend backendToUse, bool handlesAllToUse)
        : own(backendToUse)
        , handlesAll(handlesAllToUse)
    {
        available.add(own);
        addDevice(getBackendName(own), 2, 0);
    }

    DeviceInfo& addDevice(const std::string& name, int outputs, int inputs)
    {
        auto& device = devices.create();
        device.id = devices.size() - 1;
        device.name = name;
        device.backend = own;
        device.outputChannels = outputs;
        device.inputChannels = inputs;
        device.sampleRates.add(48000);
        device.currentSampleRate = 48000;
        device.preferredSampleRate = 48000;
        return device;
    }

    bool handles(Backend wanted) const override
    {
        return handlesAll || wanted == own;
    }

    const Vector<Backend>& getAvailableBackends() override { return available; }
    Backend getBackend() const override { return own; }

    Error setBackend(Backend wanted) override
    {
        stop();
        requested = wanted;
        return Error::NoError;
    }

    Vector<DeviceInfo> getDevices() override { return devices; }
    DeviceInfo getDefaultInputDevice() override { return {}; }

    DeviceInfo getDefaultOutputDevice() override
    {
        return devices.empty() ? DeviceInfo {} : devices[0];
    }

    Error start(const StreamConfig& config) override
    {
        ++numStarts;
        opened = config;
        running = startResult == Error::NoError;
        return startResult;
    }

    void stop() override { running = false; }
    bool isRunning() const override { return running; }
    Error getLastError() const override { return Error::NoError; }

    int getStreamLatency() const override { return 0; }
    int getStreamSampleRate() const override { return running ? 48000 : 0; }
    int getStreamBlockSize() const override { return running ? blockSize : 0; }

    Vector<int> getBlockSizes(const DeviceInfo& device) override
    {
        return blockSizes.empty() ? DeviceBackend::getBlockSizes(device)
                                  : blockSizes;
    }

    bool hasControlPanel() const override { return withControlPanel && running; }

    Error openControlPanel() override
    {
        ++numPanelsOpened;
        return Error::NoError;
    }

    Backend own;
    bool handlesAll;
    Backend requested = Backend::Unknown;
    Vector<Backend> available;
    Vector<DeviceInfo> devices;

    Error startResult = Error::NoError;
    StreamConfig opened;
    int numStarts = 0;
    bool running = false;

    int blockSize = 64;
    Vector<int> blockSizes;

    bool withControlPanel = false;
    int numPanelsOpened = 0;
};

// The usual system, and an ASIO of three drivers that each allow one block size.
struct WithASIO
{
    EA::OwnedVector<DeviceBackend> makeBackends()
    {
        auto backends = EA::OwnedVector<DeviceBackend> {};
        asio = &backends.createDerived<FakeBackend>(Backend::ASIO, false);
        usual = &backends.createDerived<FakeBackend>(Backend::WASAPI, true);

        asio->devices.clear();
        asio->addDevice("First Driver", 2, 2);
        asio->addDevice("Interface", 2, 2);
        asio->addDevice("Outputs Only", 2, 0);
        asio->withControlPanel = true;
        asio->blockSize = 96;
        asio->blockSizes.add(96);

        return backends;
    }

    FakeBackend* asio = nullptr;
    FakeBackend* usual = nullptr;
};
} // namespace FakeDevices
