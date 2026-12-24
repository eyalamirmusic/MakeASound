#include "DeviceInfo.h"

#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <array>

namespace MakeASound
{
namespace
{
struct BackendName
{
    Backend backend;
    const char* label;
};

constexpr auto backendNames =
    std::array {BackendName {Backend::WASAPI, "WASAPI"},
                BackendName {Backend::DirectSound, "DirectSound"},
                BackendName {Backend::WinMM, "WinMM"},
                BackendName {Backend::CoreAudio, "Core Audio"},
                BackendName {Backend::SndIO, "sndio"},
                BackendName {Backend::Audio4, "audio(4)"},
                BackendName {Backend::OSS, "OSS"},
                BackendName {Backend::PulseAudio, "PulseAudio"},
                BackendName {Backend::ALSA, "ALSA"},
                BackendName {Backend::JACK, "JACK"},
                BackendName {Backend::AAudio, "AAudio"},
                BackendName {Backend::OpenSL, "OpenSL|ES"},
                BackendName {Backend::WebAudio, "Web Audio"},
                BackendName {Backend::AudioWorklet, "AudioWorklet"},
                BackendName {Backend::Null, "Null"}};

std::string squash(std::string_view text)
{
    auto result = std::string {};

    for (auto c: text)
        if (eacp::Strings::isAsciiAlphanumeric(c))
            result += eacp::Strings::toLowerAscii(c);

    return result;
}
} // namespace

std::string getBackendName(Backend backend)
{
    for (const auto& entry: backendNames)
        if (entry.backend == backend)
            return entry.label;

    return {};
}

std::optional<Backend> getBackendFromName(std::string_view name)
{
    auto wanted = squash(name);

    if (wanted.empty())
        return std::nullopt;

    for (const auto& entry: backendNames)
    {
        if (squash(entry.label) == wanted
            || squash(Miro::enumToString(entry.backend)) == wanted)
            return entry.backend;
    }

    return std::nullopt;
}

bool DeviceInfo::isValid() const
{
    return outputChannels > 0 || inputChannels > 0;
}

bool DeviceInfo::hasChannels(bool input) const
{
    return (input ? inputChannels : outputChannels) > 0;
}

std::string getErrorMessage(Error error)
{
    switch (error)
    {
        case Error::NoError:
            return {};
        case Error::NO_DEVICES_FOUND:
            return "No audio device is available";
        case Error::INVALID_DEVICE:
            return "The audio device is no longer usable";
        case Error::DEVICE_DISCONNECT:
            return "The audio device was disconnected";
        case Error::INVALID_PARAMETER:
            return "The audio device does not support these settings";
        case Error::INVALID_USE:
            return "The audio stream was not set up correctly";
        case Error::MEMORY_ERROR:
            return "Ran out of memory opening the audio device";
        case Error::DRIVER_ERROR:
            return "The audio driver does not support this stream";
        case Error::SYSTEM_ERROR:
            return "The system audio service is unavailable";
        case Error::THREAD_ERROR:
            return "The audio device could not be started";
        case Error::NOT_SUPPORTED:
            return "This platform does not support the requested audio feature";
        case Error::PERMISSION_DENIED:
            return "Microphone access has not been granted";
        case Error::UNKNOWN_ERROR:
        default:
            return "The audio device could not be opened";
    }
}

int getDefaultNumChannels(const DeviceInfo& info, bool input)
{
    auto channels = info.outputChannels;

    if (input)
        channels = info.inputChannels;

    return std::min(2, channels);
}

bool deviceSupportsSampleRate(const DeviceInfo& device, int rate)
{
    return std::ranges::find(device.sampleRates, rate) != device.sampleRates.end();
}

int pickCompatibleSampleRate(const DeviceInfo& output, const DeviceInfo& input)
{
    auto supports = [](const DeviceInfo& device, int rate)
    { return device.sampleRates.empty() || deviceSupportsSampleRate(device, rate); };

    auto isCommon = [&](int rate)
    { return supports(output, rate) && supports(input, rate); };

    if (output.currentSampleRate > 0 && isCommon(output.currentSampleRate))
        return output.currentSampleRate;

    if (input.currentSampleRate > 0 && isCommon(input.currentSampleRate))
        return input.currentSampleRate;

    if (output.preferredSampleRate > 0 && isCommon(output.preferredSampleRate))
        return output.preferredSampleRate;

    if (input.preferredSampleRate > 0 && isCommon(input.preferredSampleRate))
        return input.preferredSampleRate;

    auto best = 0;
    for (auto rate: output.sampleRates)
        if (rate > best && isCommon(rate))
            best = rate;

    if (best > 0)
        return best;

    if (output.preferredSampleRate > 0)
        return output.preferredSampleRate;

    if (!output.sampleRates.empty())
        return output.sampleRates.front();

    if (input.preferredSampleRate > 0)
        return input.preferredSampleRate;

    if (!input.sampleRates.empty())
        return input.sampleRates.front();

    return 44100;
}

StreamParameters::StreamParameters(const DeviceInfo& deviceToUse,
                                   bool input,
                                   int numChannels,
                                   int firstCh)
    : device(deviceToUse)
    , firstChannel(firstCh)
{
    if (numChannels >= 0)
        nChannels = numChannels;
    else
        nChannels = getDefaultNumChannels(deviceToUse, input);
}

StreamParameters StreamParameters::forEndpoint(const EndpointId& endpointToUse,
                                               int numChannels,
                                               int firstCh)
{
    auto params = StreamParameters {};
    params.selection = DeviceSelection::Endpoint;
    params.endpoint = endpointToUse;
    params.nChannels = numChannels;
    params.firstChannel = firstCh;

    return params;
}

StreamParameters StreamParameters::forSystemDefault(int numChannels, int firstCh)
{
    auto params = StreamParameters {};
    params.selection = DeviceSelection::SystemDefault;
    params.nChannels = numChannels;
    params.firstChannel = firstCh;

    return params;
}

bool EndpointId::isValid() const
{
    return !value.empty();
}

int getNumChannels(const std::optional<StreamParameters>& params)
{
    if (params)
        return params->nChannels;

    return 0;
}

int StreamConfig::getInputChannels() const
{
    return getNumChannels(input);
}
int StreamConfig::getOutputChannels() const
{
    return getNumChannels(output);
}

Buffer AudioCallbackInfo::getInput() const noexcept
{
    return {inputChannels, numInputs, numSamples};
}

Buffer AudioCallbackInfo::getOutput() const noexcept
{
    return {outputChannels, numOutputs, numSamples};
}

bool AudioCallbackInfo::operator==(const AudioCallbackInfo& other) const
{
    return numInputs == other.numInputs && numOutputs == other.numOutputs
           && sampleRate == other.sampleRate && maxBlockSize == other.maxBlockSize;
}

bool AudioCallbackInfo::operator!=(const AudioCallbackInfo& other) const
{
    return !operator==(other);
}

} // namespace MakeASound
