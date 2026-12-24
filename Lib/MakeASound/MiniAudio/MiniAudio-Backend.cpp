#include "MiniAudio-Backend.h"
#include "CustomBackend.h"

#include <algorithm>

namespace MakeASound::MiniAudio
{

Error getError(ma_result result)
{
    switch (result)
    {
        case MA_SUCCESS:
            return Error::NoError;
        case MA_NO_DEVICE:
        case MA_DOES_NOT_EXIST:
            return Error::NO_DEVICES_FOUND;
        case MA_INVALID_DEVICE_CONFIG:
        case MA_DEVICE_NOT_INITIALIZED:
        case MA_DEVICE_ALREADY_INITIALIZED:
        case MA_DEVICE_NOT_STARTED:
        case MA_DEVICE_NOT_STOPPED:
            return Error::INVALID_DEVICE;
        case MA_INVALID_ARGS:
            return Error::INVALID_PARAMETER;
        case MA_INVALID_OPERATION:
            return Error::INVALID_USE;
        case MA_OUT_OF_MEMORY:
            return Error::MEMORY_ERROR;
        case MA_DEVICE_TYPE_NOT_SUPPORTED:
        case MA_BACKEND_NOT_ENABLED:
        case MA_NO_BACKEND:
            return Error::DRIVER_ERROR;
        case MA_FAILED_TO_OPEN_BACKEND_DEVICE:
        case MA_FAILED_TO_INIT_BACKEND:
            return Error::SYSTEM_ERROR;
        case MA_FAILED_TO_START_BACKEND_DEVICE:
        case MA_FAILED_TO_STOP_BACKEND_DEVICE:
            return Error::THREAD_ERROR;
        case MA_ACCESS_DENIED:
            return Error::PERMISSION_DENIED;
        default:
            return Error::UNKNOWN_ERROR;
    }
}

DeviceNotification getNotification(ma_device_notification_type type)
{
    switch (type)
    {
        case ma_device_notification_type_started:
            return DeviceNotification::Started;
        case ma_device_notification_type_rerouted:
            return DeviceNotification::Rerouted;
        case ma_device_notification_type_interruption_began:
            return DeviceNotification::InterruptionBegan;
        case ma_device_notification_type_interruption_ended:
            return DeviceNotification::InterruptionEnded;
        case ma_device_notification_type_unlocked:
            return DeviceNotification::Unlocked;
        case ma_device_notification_type_stopped:
        default:
            return DeviceNotification::Stopped;
    }
}

Backend getBackend(ma_backend backend)
{
    switch (backend)
    {
        case ma_backend_wasapi:
            return Backend::WASAPI;
        case ma_backend_dsound:
            return Backend::DirectSound;
        case ma_backend_winmm:
            return Backend::WinMM;
        case ma_backend_coreaudio:
            return Backend::CoreAudio;
        case ma_backend_sndio:
            return Backend::SndIO;
        case ma_backend_audio4:
            return Backend::Audio4;
        case ma_backend_oss:
            return Backend::OSS;
        case ma_backend_pulseaudio:
            return Backend::PulseAudio;
        case ma_backend_alsa:
            return Backend::ALSA;
        case ma_backend_jack:
            return Backend::JACK;
        case ma_backend_aaudio:
            return Backend::AAudio;
        case ma_backend_opensl:
            return Backend::OpenSL;
        case ma_backend_webaudio:
            return Backend::WebAudio;
        case ma_backend_null:
            return Backend::Null;
        case ma_backend_custom:
            return getCustomBackend();
        default:
            return Backend::Unknown;
    }
}

ma_backend getMaBackend(Backend backend)
{
    switch (backend)
    {
        case Backend::WASAPI:
            return ma_backend_wasapi;
        case Backend::DirectSound:
            return ma_backend_dsound;
        case Backend::WinMM:
            return ma_backend_winmm;
        case Backend::CoreAudio:
            return ma_backend_coreaudio;
        case Backend::SndIO:
            return ma_backend_sndio;
        case Backend::Audio4:
            return ma_backend_audio4;
        case Backend::OSS:
            return ma_backend_oss;
        case Backend::PulseAudio:
            return ma_backend_pulseaudio;
        case Backend::ALSA:
            return ma_backend_alsa;
        case Backend::JACK:
            return ma_backend_jack;
        case Backend::AAudio:
            return ma_backend_aaudio;
        case Backend::OpenSL:
            return ma_backend_opensl;
        case Backend::WebAudio:
            return ma_backend_webaudio;
        case Backend::AudioWorklet:
            return ma_backend_custom;
        case Backend::Null:
        case Backend::Unknown:
        default:
            return ma_backend_null;
    }
}

Vector<ma_backend> getDefaultBackendOrder(Backend custom)
{
    auto order = Vector<ma_backend> {};

    if (custom == Backend::Unknown)
        return order;

    order.add(ma_backend_custom);

    for (auto i = 0; i < MA_BACKEND_COUNT; ++i)
    {
        auto candidate = static_cast<ma_backend>(i);

        if (candidate != ma_backend_custom && ma_is_backend_enabled(candidate))
            order.add(candidate);
    }

    return order;
}

Vector<Backend> probeAvailableBackends()
{
    auto backends = Vector<Backend> {};

    for (auto i = 0; i < MA_BACKEND_COUNT; ++i)
    {
        auto candidate = static_cast<ma_backend>(i);

        if (candidate == ma_backend_null)
            continue;

        if (candidate == ma_backend_custom && getCustomBackend() == Backend::Unknown)
            continue;

        if (!ma_is_backend_enabled(candidate))
            continue;

        auto config = ma_context_config_init();
        setCustomBackend(config);

        auto probe = ma_context {};

        if (ma_context_init(&candidate, 1, &config, &probe) != MA_SUCCESS)
            continue;

        ma_context_uninit(&probe);
        backends.add(getBackend(candidate));
    }

    return backends;
}

Vector<int> collectSampleRates(const ma_device_info& info)
{
    static constexpr int standardRates[] = {8000,
                                            11025,
                                            16000,
                                            22050,
                                            24000,
                                            32000,
                                            44100,
                                            48000,
                                            88200,
                                            96000,
                                            176400,
                                            192000,
                                            352800,
                                            384000};

    auto rates = Vector<int> {};

    for (auto i = 0u; i < info.nativeDataFormatCount; ++i)
    {
        auto rate = static_cast<int>(info.nativeDataFormats[i].sampleRate);

        if (rate == 0)
            for (auto standard: standardRates)
                rates.addIfNotThere(standard);
        else
            rates.addIfNotThere(rate);
    }

    rates.sort();
    return rates;
}

int collectChannelCount(const ma_device_info& info)
{
    constexpr auto anyChannelCount = 2;

    auto channels = 0;

    for (auto i = 0u; i < info.nativeDataFormatCount; ++i)
    {
        auto entry = static_cast<int>(info.nativeDataFormats[i].channels);
        channels = std::max(channels, entry == 0 ? anyChannelCount : entry);
    }

    return channels;
}

int pickPreferredSampleRate(const Vector<int>& rates)
{
    if (rates.contains(48000))
        return 48000;

    if (rates.contains(44100))
        return 44100;

    if (!rates.empty())
        return rates.front();

    return 0;
}

namespace
{
template <typename Char>
std::string getAsciiString(std::span<const Char> text)
{
    auto result = std::string {};

    for (auto unit: text)
    {
        if (unit == 0)
            break;

        if (unit > 0x7f)
            return {};

        result += static_cast<char>(unit);
    }

    return result;
}

std::string getHexString(std::span<const ma_uint8> bytes)
{
    constexpr auto digits = std::string_view {"0123456789abcdef"};

    auto result = std::string {};

    for (auto byte: bytes)
    {
        result += digits[byte >> 4];
        result += digits[byte & 0xf];
    }

    return result;
}

bool isFlaggedDefault(const ma_device_info& info)
{
    return info.isDefault != 0;
}
} // namespace

std::string getEndpointValue(ma_backend backend, const ma_device_id& id)
{
    switch (backend)
    {
        case ma_backend_wasapi:
            return getAsciiString(std::span<const ma_wchar_win32> {id.wasapi});
        case ma_backend_dsound:
            return getHexString(id.dsound);
        case ma_backend_winmm:
            return std::to_string(id.winmm);
        case ma_backend_coreaudio:
            return id.coreaudio;
        case ma_backend_sndio:
            return id.sndio;
        case ma_backend_audio4:
            return id.audio4;
        case ma_backend_oss:
            return id.oss;
        case ma_backend_pulseaudio:
            return id.pulse;
        case ma_backend_alsa:
            return id.alsa;
        case ma_backend_opensl:
            return std::to_string(id.opensl);
        case ma_backend_null:
            return std::to_string(id.nullbackend);
        case ma_backend_aaudio:
        case ma_backend_jack:
        case ma_backend_webaudio:
        case ma_backend_custom:
        default:
            return {};
    }
}

Vector<Endpoint> collectEndpoints(ma_backend backend,
                                  std::span<const ma_device_info> playback,
                                  std::span<const ma_device_info> capture)
{
    auto endpoints = Vector<Endpoint> {};

    auto add = [&](const ma_device_info& info, bool input, bool isDefault)
    {
        auto endpoint = Endpoint {};
        endpoint.deviceId = info.id;
        endpoint.info.name = info.name;
        endpoint.info.isDefault = isDefault;
        endpoint.info.id = {.backend = getBackend(backend),
                            .input = input,
                            .value = getEndpointValue(backend, info.id)};
        endpoints.add(std::move(endpoint));
    };

    for (const auto& info: playback)
        add(info, false, isFlaggedDefault(info));

    // Core Audio's enumeration also flags the capture side of the default output.
    auto isDefaultOutput = [&](const ma_device_info& info)
    {
        return std::any_of(playback.begin(),
                           playback.end(),
                           [&](const ma_device_info& output)
                           {
                               return isFlaggedDefault(output)
                                      && ma_device_id_equal(&output.id, &info.id);
                           });
    };

    auto defaultInputs =
        std::count_if(capture.begin(), capture.end(), isFlaggedDefault);

    for (const auto& info: capture)
        add(info,
            true,
            isFlaggedDefault(info)
                && (defaultInputs == 1 || !isDefaultOutput(info)));

    return endpoints;
}

SampleFormat getSampleFormat(ma_format format)
{
    switch (format)
    {
        case ma_format_u8:
            return SampleFormat::UInt8;
        case ma_format_s16:
            return SampleFormat::Int16;
        case ma_format_s24:
            return SampleFormat::Int24;
        case ma_format_s32:
            return SampleFormat::Int32;
        case ma_format_f32:
            return SampleFormat::Float32;
        case ma_format_unknown:
        case ma_format_count:
        default:
            return SampleFormat::Unknown;
    }
}

EndpointFormat collectEndpointFormat(const ma_device_info& info)
{
    auto format = EndpointFormat {};
    format.sampleRates = collectSampleRates(info);

    for (auto i = 0u; i < info.nativeDataFormatCount; ++i)
    {
        const auto& entry = info.nativeDataFormats[i];

        if ((entry.flags & MA_DATA_FORMAT_FLAG_EXCLUSIVE_MODE) != 0)
            continue;

        format.sampleFormat = getSampleFormat(entry.format);
        format.sampleRate = static_cast<int>(entry.sampleRate);
        format.channels = static_cast<int>(entry.channels);
        break;
    }

    return format;
}

} // namespace MakeASound::MiniAudio
