// Endpoints: one direction of one device, by the backend's own id. The collecting
// cases build ma_device_info by hand; the stream cases open miniaudio's null
// backend; the listing prints this machine's own endpoints, and asserts nothing on
// a machine without any.

#include <MakeASound/MakeASound.h>
#include <MakeASound/MiniAudio/MiniAudio-Backend.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace EndpointTests
{
using namespace nano;
using namespace MakeASound;
using MiniAudio::collectEndpointFormat;
using MiniAudio::collectEndpoints;
using MiniAudio::getEndpointValue;

namespace
{
ma_device_info
    makeCoreAudioDevice(const char* uid, const char* name, bool isDefault = false)
{
    auto info = ma_device_info {};
    std::snprintf(info.id.coreaudio, sizeof(info.id.coreaudio), "%s", uid);
    std::snprintf(info.name, sizeof(info.name), "%s", name);
    info.isDefault = isDefault ? MA_TRUE : MA_FALSE;

    return info;
}

void addFormat(ma_device_info& info,
               ma_format format,
               int channels,
               int sampleRate,
               ma_uint32 flags = 0)
{
    auto& entry = info.nativeDataFormats[info.nativeDataFormatCount++];
    entry.format = format;
    entry.channels = static_cast<ma_uint32>(channels);
    entry.sampleRate = static_cast<ma_uint32>(sampleRate);
    entry.flags = flags;
}

auto tDuplicates = test("Endpoints/tellsDevicesOfOneNameApart") = []
{
    auto playback = Vector<ma_device_info> {};
    playback.add(makeCoreAudioDevice("usb-1", "USB Audio"));
    playback.add(makeCoreAudioDevice("usb-2", "USB Audio"));

    auto endpoints = collectEndpoints(ma_backend_coreaudio, playback, {});

    check(endpoints.size() == 2);
    check(endpoints[0].info.name == endpoints[1].info.name);
    check(endpoints[0].info.id != endpoints[1].info.id);
    check(endpoints[1].info.id.value == "usb-2");
};

auto tDuplex = test("Endpoints/keepsTheSidesOfADeviceApart") = []
{
    auto device = Vector<ma_device_info> {};
    device.add(makeCoreAudioDevice("interface", "Interface"));

    auto endpoints = collectEndpoints(ma_backend_coreaudio, device, device);

    check(endpoints.size() == 2);
    check(!endpoints[0].info.id.input);
    check(endpoints[1].info.id.input);
    check(endpoints[0].info.id.value == endpoints[1].info.id.value);
    check(endpoints[0].info.id != endpoints[1].info.id);
};

auto tDefaultInput = test("Endpoints/flagsOneDefaultInput") = []
{
    auto playback = Vector<ma_device_info> {};
    playback.add(makeCoreAudioDevice("interface", "Interface", true));

    auto capture = Vector<ma_device_info> {};
    capture.add(makeCoreAudioDevice("interface", "Interface", true));
    capture.add(makeCoreAudioDevice("mic", "Microphone", true));

    auto endpoints = collectEndpoints(ma_backend_coreaudio, playback, capture);

    check(endpoints.size() == 3);
    check(endpoints[0].info.isDefault);
    check(!endpoints[1].info.isDefault);
    check(endpoints[2].info.isDefault);

    capture.pop_back();
    endpoints = collectEndpoints(ma_backend_coreaudio, playback, capture);

    check(endpoints.size() == 2);
    check(endpoints[1].info.isDefault);
};

auto tRoundTrip = test("Endpoints/idSurvivesSerialization") = []
{
    auto id = EndpointId {.backend = Backend::WASAPI,
                          .input = true,
                          .value = "{0.0.1.00000000}.{a-guid}"};

    auto restored =
        Miro::createFromJSON<EndpointId>(Miro::Json::parse(Miro::toJSONString(id)));

    check(restored == id);

    restored.input = false;
    check(restored != id);
};

auto tValues = test("Endpoints/readsEachBackendsId") = []
{
    auto wasapi = ma_device_id {};
    wasapi.wasapi[0] = 'a';
    wasapi.wasapi[1] = '}';
    check(getEndpointValue(ma_backend_wasapi, wasapi) == "a}");

    auto directSound = ma_device_id {};
    directSound.dsound[0] = 0x0f;
    directSound.dsound[15] = 0xa0;
    check(getEndpointValue(ma_backend_dsound, directSound)
          == "0f0000000000000000000000000000a0");

    auto pulse = ma_device_id {};
    std::strncpy(pulse.pulse, "alsa_output.pci", sizeof(pulse.pulse) - 1);
    check(getEndpointValue(ma_backend_pulseaudio, pulse) == "alsa_output.pci");

    check(getEndpointValue(ma_backend_webaudio, {}).empty());
    check(!EndpointId {.backend = Backend::WebAudio}.isValid());
};

auto tFormat = test("Endpoints/readsTheSharedFormat") = []
{
    auto info = ma_device_info {};
    addFormat(info, ma_format_s24, 8, 96000, MA_DATA_FORMAT_FLAG_EXCLUSIVE_MODE);
    addFormat(info, ma_format_s16, 2, 44100);

    auto format = collectEndpointFormat(info);

    check(format.sampleFormat == SampleFormat::Int16);
    check(format.channels == 2);
    check(format.sampleRate == 44100);
    check(format.sampleRates.contains(96000));

    check(collectEndpointFormat({}).sampleFormat == SampleFormat::Unknown);
    check(collectEndpointFormat({}).channels == 0);
};

auto tNotSerialized = test("Endpoints/leavesSavedParametersAsTheyWere") = []
{
    auto plain = StreamParameters {};
    plain.nChannels = 2;

    check(Miro::toJSONString(StreamParameters::forSystemDefault(2))
          == Miro::toJSONString(plain));
};

struct NullStream
{
    NullStream()
    {
        manager.setAutoRecover(false);
        manager.setBackend(Backend::Null);
    }

    Error startOutput(const StreamParameters& output)
    {
        auto config = StreamConfig {};
        config.output = output;
        config.sampleRate = 48000;
        config.maxBlockSize = 256;

        return manager.start(config, [](AudioCallbackInfo&) {});
    }

    EndpointId findEndpoint(bool input) const
    {
        for (const auto& endpoint: manager.getEndpoints())
            if (endpoint.id.input == input)
                return endpoint.id;

        return {};
    }

    DeviceManager manager;
};

auto tOpensEndpoint = test("Endpoints/opensAStreamByEndpoint") = []
{
    auto stream = NullStream {};
    auto output = stream.findEndpoint(false);

    check(output.isValid());
    check(stream.startOutput(StreamParameters::forEndpoint(output, 2))
          == Error::NoError);
    check(stream.manager.isRunning());
};

auto tOpensDefault = test("Endpoints/opensTheSystemDefault") = []
{
    auto stream = NullStream {};

    check(stream.startOutput(StreamParameters::forSystemDefault(2))
          == Error::NoError);
    check(stream.manager.isRunning());
};

auto tRefuses = test("Endpoints/refusesAnAbsentOrMisplacedEndpoint") = []
{
    auto stream = NullStream {};

    auto absent = stream.findEndpoint(false);
    absent.value = "no-such-device";

    check(stream.startOutput(StreamParameters::forEndpoint(absent, 2))
          == Error::NO_DEVICES_FOUND);
    check(stream.startOutput(StreamParameters::forEndpoint({}, 2))
          == Error::NO_DEVICES_FOUND);

    auto input = stream.findEndpoint(true);

    check(input.isValid());
    check(stream.startOutput(StreamParameters::forEndpoint(input, 2))
          == Error::INVALID_PARAMETER);
    check(!stream.manager.isRunning());
};

// Renders silence; returns early where the machine cannot open its own output.
auto tOpensReal = test("Endpoints/opensThisMachinesDefaultOutput") = []
{
    auto manager = DeviceManager {};
    manager.setAutoRecover(false);

    auto silence = [](AudioCallbackInfo&) {};
    auto config = manager.getDefaultOutputConfig();

    if (manager.start(config, silence) != Error::NoError)
        return;

    config.output = StreamParameters::forSystemDefault(2);
    check(manager.start(config, silence) == Error::NoError);
    check(manager.isRunning());

    for (const auto& endpoint: manager.getEndpoints())
    {
        if (!endpoint.isDefault || endpoint.id.input || !endpoint.id.isValid())
            continue;

        config.output = StreamParameters::forEndpoint(endpoint.id, 2);
        check(manager.start(config, silence) == Error::NoError);
        check(manager.isRunning());

        auto byId = manager.getEndpointFormat(endpoint.id);
        auto byDefault = manager.getDefaultEndpointFormat(false);
        check(byId.channels == byDefault.channels);
        check(byId.sampleRate == byDefault.sampleRate);
    }
};

void printEndpoint(const EndpointInfo& endpoint, const EndpointFormat& format)
{
    std::printf("%s %s%s | %s | %s | format %d, %d Hz, %d ch\n",
                getBackendName(endpoint.id.backend).c_str(),
                endpoint.id.input ? "in " : "out",
                endpoint.isDefault ? "*" : " ",
                endpoint.name.c_str(),
                endpoint.id.value.c_str(),
                static_cast<int>(format.sampleFormat),
                format.sampleRate,
                format.channels);
}

auto tListing = test("Endpoints/listsThisMachinesEndpointsAlikeTwice") = []
{
    auto first = DeviceManager {};
    auto second = DeviceManager {};

    auto endpoints = first.getEndpoints();
    auto again = second.getEndpoints();

    // A sound server can add or drop a device between the two.
    auto sameDevices = endpoints.size() == again.size();

    for (const auto& endpoint: endpoints)
    {
        printEndpoint(endpoint, first.getEndpointFormat(endpoint.id));

        if (sameDevices && endpoint.id.isValid())
            check(std::any_of(again.begin(),
                              again.end(),
                              [&](const EndpointInfo& other)
                              { return other.id == endpoint.id; }));
    }
};
} // namespace
} // namespace EndpointTests
