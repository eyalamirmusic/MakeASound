// How the miniaudio backend reads a device's native formats into a DeviceInfo.
// The cases build ma_device_info by hand, the way each miniaudio backend fills it
// in, so no device has to exist and they run on a headless runner too.

#include <MakeASound/MakeASound.h>
#include <MakeASound/MiniAudio/MiniAudio-Backend.h>
#include <MakeASound/MiniAudio/CustomBackend.h>

#include <NanoTest/NanoTest.h>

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

// The web's AudioWorklet backend is miniaudio's custom one, and answers as Web
// Audio: asking for Web Audio by name must reach it, not the disabled
// ScriptProcessor. Elsewhere there is no custom backend to name.
auto tCustomBackend = test("MiniAudioDeviceInfo/namesTheCustomBackend") = []
{
    using namespace MakeASound;

    auto custom = MiniAudio::getCustomBackend();

    check(MiniAudio::getBackend(ma_backend_custom) == custom);

    if (custom != Backend::Unknown)
        check(MiniAudio::getMaBackend(custom) == ma_backend_custom);
};

} // namespace
} // namespace MiniAudioDeviceInfoTests
