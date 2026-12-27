// How the miniaudio backend reads a device's native formats into a DeviceInfo.
// The cases build ma_device_info by hand, the way each miniaudio backend fills it
// in, so no device has to exist and they run on a headless runner too.

#include <MakeASound/MakeASound.h>
#include <MakeASound/MiniAudio/MiniAudio-Backend.h>
#include <MakeASound/MiniAudio/CustomBackend.h>
#include <MakeASound/MiniAudio/MiniAudioDeviceManager.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>

namespace MiniAudioDeviceInfoTests
{
using namespace nano;
using MakeASound::DeviceInfo;
using MakeASound::MiniAudio::collectChannelCount;
using MakeASound::MiniAudio::collectSampleRates;
using MakeASound::MiniAudio::pickPreferredSampleRate;

namespace
{
struct Format
{
    int channels = 0;
    int sampleRate = 0;
};

ma_device_info makeInfo(std::initializer_list<Format> formats)
{
    auto info = ma_device_info {};

    for (auto format: formats)
    {
        auto& entry = info.nativeDataFormats[info.nativeDataFormatCount++];
        entry.format = ma_format_f32;
        entry.channels = static_cast<ma_uint32>(format.channels);
        entry.sampleRate = static_cast<ma_uint32>(format.sampleRate);
    }

    return info;
}

auto tWidestFormat = test("MiniAudioDeviceInfo/takesTheWidestNativeFormat") = []
{
    auto info = makeInfo({{2, 48000}, {6, 48000}, {1, 44100}});

    check(collectChannelCount(info) == 6);
};

auto tNoFormats = test("MiniAudioDeviceInfo/reportsNoChannelsForNoFormats") = []
{
    auto info = makeInfo({});

    check(collectChannelCount(info) == 0);
};

// miniaudio's Web Audio backend reports one entry with channels == 0, meaning any
// count is supported. Read as a count, that left the browser's default output with
// no channels, so the default config had no output and Player::start() failed with
// NO_DEVICES_FOUND.
auto tAnyChannels = test("MiniAudioDeviceInfo/readsZeroChannelsAsAnyCount") = []
{
    auto info = makeInfo({{0, 48000}});

    check(collectChannelCount(info) == 2);

    auto device = DeviceInfo {};
    device.outputChannels = collectChannelCount(info);
    device.inputChannels = collectChannelCount(info);

    check(device.hasChannels(false));
    check(device.hasChannels(true));
};

// The Null backend reports channels == 0 and sampleRate == 0: anything goes.
auto tAnyFormat = test("MiniAudioDeviceInfo/readsAnAnyFormatEntry") = []
{
    auto info = makeInfo({{0, 0}});

    check(collectChannelCount(info) == 2);

    auto rates = collectSampleRates(info);
    check(rates.contains(44100));
    check(rates.contains(48000));
    check(pickPreferredSampleRate(rates) == 48000);
};

// A fixed entry beside an "any" one: the device can still do the default.
auto tAnyBesideFixed = test("MiniAudioDeviceInfo/keepsAWiderFixedFormat") = []
{
    check(collectChannelCount(makeInfo({{0, 48000}, {1, 48000}})) == 2);
    check(collectChannelCount(makeInfo({{0, 48000}, {8, 48000}})) == 8);
};

// The web's AudioWorklet backend is miniaudio's custom one, where an executable
// has it (THREADS); Web Audio stays the ScriptProcessor. Elsewhere there is no
// custom backend to name.
auto tCustomBackend = test("MiniAudioDeviceInfo/namesTheCustomBackend") = []
{
    using namespace MakeASound;

    check(MiniAudio::getBackend(ma_backend_custom) == MiniAudio::getCustomBackend());
    check(MiniAudio::getMaBackend(Backend::AudioWorklet) == ma_backend_custom);
    check(MiniAudio::getMaBackend(Backend::WebAudio) == ma_backend_webaudio);
};

auto tForeignBackend =
    test("MiniAudioDeviceInfo/refusesABackendThatIsNotItsOwn") = []
{
    using namespace MakeASound;

    check(!MiniAudio::hasMaBackend(Backend::ASIO));
    check(!MiniAudio::hasMaBackend(Backend::Unknown));
    check(MiniAudio::hasMaBackend(Backend::Null));

    auto manager = MiniAudio::DeviceManager {};

    check(manager.setBackend(Backend::ASIO) == Error::NOT_SUPPORTED);
    check(manager.getBackend() == Backend::Unknown);
    check(manager.getDevices().empty());
};

// With no custom backend the order is miniaudio's own; with one, it goes first
// and miniaudio's follow as its fallbacks.
auto tBackendOrder = test("MiniAudioDeviceInfo/putsTheCustomBackendFirst") = []
{
    using namespace MakeASound;

    check(MiniAudio::getDefaultBackendOrder(Backend::Unknown).empty());

    auto order = MiniAudio::getDefaultBackendOrder(Backend::AudioWorklet);

    check(!order.empty() && order.front() == ma_backend_custom);
    check(std::count(order.begin(), order.end(), ma_backend_custom) == 1);

    if (ma_is_backend_enabled(ma_backend_webaudio))
        check(order.contains(ma_backend_webaudio));
};

} // namespace
} // namespace MiniAudioDeviceInfoTests
