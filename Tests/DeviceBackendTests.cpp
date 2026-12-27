// DeviceManager over scripted device systems: which one setBackend picks, and what
// survives the switch. No real device is touched.

#include "FakeDeviceBackend.h"

#include <NanoTest/NanoTest.h>

#include <utility>

namespace DeviceBackendTests
{
using namespace nano;
using namespace MakeASound;
using FakeDevices::FakeBackend;

namespace
{
struct TwoSystems
{
    TwoSystems()
        : manager(DeviceBackendTestAccess::make(makeBackends()))
    {
    }

    EA::OwnedVector<DeviceBackend> makeBackends()
    {
        auto backends = EA::OwnedVector<DeviceBackend> {};
        special = &backends.createDerived<FakeBackend>(Backend::JACK, false);
        usual = &backends.createDerived<FakeBackend>(Backend::ALSA, true);
        return backends;
    }

    Error start()
    {
        return manager.start(manager.getDefaultOutputConfig(),
                             [this](AudioCallbackInfo& info)
                             { lastWasDirty = info.dirty; });
    }

    FakeBackend* special = nullptr;
    FakeBackend* usual = nullptr;
    bool lastWasDirty = false;
    DeviceManager manager;
};

auto tPicks = test("DeviceBackend/setBackendPicksTheSystemThatHandlesIt") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;

    check(manager.getBackend() == Backend::ALSA);
    check(manager.getAvailableBackends()
          == Vector<Backend> {Backend::ALSA, Backend::JACK});

    check(manager.setBackend(Backend::JACK) == Error::NoError);
    check(manager.getBackend() == Backend::JACK);
    check(systems.special->requested == Backend::JACK);
    check(manager.getDevices()[0].name == systems.special->devices[0].name);

    check(manager.setBackend(Backend::Unknown) == Error::NoError);
    check(manager.getBackend() == Backend::ALSA);
};

auto tControlPanel = test("DeviceBackend/controlPanelIsTheRunningDrivers") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;
    systems.special->withControlPanel = true;

    check(systems.start() == Error::NoError);
    check(!manager.hasControlPanel());
    check(manager.openControlPanel() == Error::NOT_SUPPORTED);

    manager.setBackend(Backend::JACK);
    check(!manager.hasControlPanel());

    check(systems.start() == Error::NoError);
    check(manager.hasControlPanel());
    check(manager.openControlPanel() == Error::NoError);
    check(systems.special->numPanelsOpened == 1);

    manager.stop();
    check(!manager.hasControlPanel());
    check(manager.openControlPanel() == Error::NOT_SUPPORTED);
    check(systems.special->numPanelsOpened == 1);
};

auto tBlockSizes = test("DeviceBackend/blockSizesAreTheCurrentSystems") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;
    systems.special->blockSizes = {96, 480};

    auto usualDevice = manager.getDevices()[0];
    check(manager.getBlockSizes(usualDevice) == getSupportedBlockSizes(usualDevice));

    manager.setBackend(Backend::JACK);
    check(manager.getBlockSizes(manager.getDevices()[0]) == Vector<int> {96, 480});
};

auto tBlockSizeDropdown = test("DeviceBackend/blockSizeDropdownAsksTheSystem") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;
    systems.special->blockSizes = {96, 480};
    manager.setBackend(Backend::JACK);

    auto id = manager.getDevices()[0].id;
    auto dropdown = UIDeviceManager {manager}.makeBlockSizeDropdown(id, 480);

    check(dropdown.items.size() == 2);
    check(dropdown.items[0].id == 96);
    check(dropdown.items[1].id == 480);
    check(dropdown.currentId == 480);
};

auto tStops = test("DeviceBackend/switchingStopsTheSystemItLeaves") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;

    check(systems.start() == Error::NoError);
    check(systems.usual->running);

    manager.setBackend(Backend::JACK);
    check(!systems.usual->running);
    check(!manager.isRunning());

    check(systems.start() == Error::NoError);
    check(systems.special->running);
    check(!systems.usual->running);

    manager.stop();
    check(!systems.special->running);
};

auto tSettingsSurvive = test("DeviceBackend/hostSettingsSurviveASwitch") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;

    auto session = SessionConfig {};
    session.preferredSampleRate = 44100;

    manager.setSessionConfig(session);
    manager.setAutoRecover(false);
    manager.setBackend(Backend::JACK);

    check(manager.getSessionConfig().preferredSampleRate == 44100);
    check(!systems.special->autoRecover);
};

auto tNotifications = test("DeviceBackend/notificationsSurviveASwitch") = []
{
    auto systems = TwoSystems {};
    auto& manager = systems.manager;
    auto heard = 0;

    manager.setNotificationCallback([&heard](DeviceNotification) { ++heard; });

    systems.usual->notify(DeviceNotification::Stopped);
    manager.setBackend(Backend::JACK);
    systems.special->notify(DeviceNotification::Rerouted);

    auto drained = manager.drainNotifications();

    check(heard == 2);
    check(drained.size() == 2);
    check(drained[0] == DeviceNotification::Stopped);
    check(drained[1] == DeviceNotification::Rerouted);
};

auto tDirty = test("DeviceBackend/everySystemsFirstBlockIsDirty") = []
{
    auto systems = TwoSystems {};
    auto info = AudioCallbackInfo {};
    info.sampleRate = 48000;

    auto firstBlockIsDirty = [&](FakeBackend& backend)
    {
        systems.start();

        info.dirty = false;
        backend.callback(info);
        auto first = systems.lastWasDirty;

        info.dirty = false;
        backend.callback(info);

        return first && !systems.lastWasDirty;
    };

    check(firstBlockIsDirty(*systems.usual));

    systems.manager.setBackend(Backend::JACK);
    check(firstBlockIsDirty(*systems.special));
};
} // namespace
} // namespace DeviceBackendTests
