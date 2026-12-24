#pragma once

#include <Miro/Miro.h>

#include "../Common/Common.h"
#include "../Audio/Buffer.h"

#include <optional>
#include <string>
#include <string_view>
#include <functional>

namespace MakeASound
{

// Unknown means "let the backend pick".
enum class Backend
{
    Unknown,
    WASAPI,
    DirectSound,
    WinMM,
    CoreAudio,
    SndIO,
    Audio4,
    OSS,
    PulseAudio,
    ALSA,
    JACK,
    AAudio,
    OpenSL,
    WebAudio,
    Null,
    // Needs a THREADS build and a cross-origin isolated page.
    AudioWorklet
};

// Display spelling — "Core Audio", not "CoreAudio". Empty for Backend::Unknown.
std::string getBackendName(Backend backend);

// Ignores case, spaces and punctuation: "Core Audio" and "core-audio" both match.
std::optional<Backend> getBackendFromName(std::string_view name);

struct DeviceInfo
{
    // False for the blank DeviceInfo returned when there is no device.
    bool isValid() const;

    // Check before asking for a side: a missing side fails the whole open.
    bool hasChannels(bool input) const;

    int id {};
    std::string name;

    // Ids are per backend; see DeviceManager::setBackend.
    Backend backend {Backend::Unknown};

    int outputChannels {};
    int inputChannels {};
    int duplexChannels {};
    bool isDefaultOutput {false};
    bool isDefaultInput {false};
    Vector<int> sampleRates;

    // A snapshot taken at enumeration; falls back to preferredSampleRate.
    int currentSampleRate {};
    int preferredSampleRate {};

    MIRO_REFLECT(id,
                 name,
                 backend,
                 outputChannels,
                 inputChannels,
                 duplexChannels,
                 isDefaultOutput,
                 isDefaultInput,
                 sampleRates,
                 currentSampleRate,
                 preferredSampleRate)
};

// One direction of one device. Kept by the backend across runs; see README.md.
struct EndpointId
{
    // False where the backend has no id to give: only the system default opens there.
    bool isValid() const;

    bool operator==(const EndpointId& other) const = default;

    Backend backend {Backend::Unknown};
    bool input {false};

    // Opaque.
    std::string value;

    MIRO_REFLECT(backend, input, value)
};

struct EndpointInfo
{
    EndpointId id;
    std::string name;
    bool isDefault {false};
};

enum class SampleFormat
{
    Unknown,
    UInt8,
    Int16,
    Int24,
    Int32,
    Float32
};

struct EndpointFormat
{
    // What the device runs, ahead of any conversion for the stream.
    SampleFormat sampleFormat {SampleFormat::Unknown};

    // 0 where unknown, or where the backend takes any.
    int sampleRate {};
    int channels {};

    Vector<int> sampleRates;
};

enum class Error
{
    NoError,
    UNKNOWN_ERROR,
    NO_DEVICES_FOUND,
    INVALID_DEVICE,
    DEVICE_DISCONNECT,
    MEMORY_ERROR,
    INVALID_PARAMETER,
    INVALID_USE,
    DRIVER_ERROR,
    SYSTEM_ERROR,
    THREAD_ERROR,

    // The platform has no such feature (voice processing off Apple).
    NOT_SUPPORTED,

    // With autoRecover on, the stream starts (Started) once the user grants access.
    PERMISSION_DENIED
};

// A message fit to put in front of a user. Empty for NoError.
std::string getErrorMessage(Error error);

int getDefaultNumChannels(const DeviceInfo& info, bool input);
bool deviceSupportsSampleRate(const DeviceInfo& device, int rate);

// Prefers the output's preferred rate, then the input's, then the highest common
// rate, then output-only and input-only fallbacks.
int pickCompatibleSampleRate(const DeviceInfo& output, const DeviceInfo& input);

enum class DeviceSelection
{
    // By StreamParameters::device.
    Device,

    // By StreamParameters::endpoint; NO_DEVICES_FOUND while it is absent.
    Endpoint,

    // Follows the system's choice as it changes, where the backend can.
    SystemDefault
};

struct StreamParameters
{
    StreamParameters() = default;
    StreamParameters(const DeviceInfo& deviceToUse,
                     bool input,
                     int numChannels = -1,
                     int firstCh = 0);

    // Channels past the device's own are dropped from the callback's buffers.
    static StreamParameters forEndpoint(const EndpointId& endpointToUse,
                                        int numChannels,
                                        int firstCh = 0);
    static StreamParameters forSystemDefault(int numChannels, int firstCh = 0);

    DeviceInfo device;

    // Uses the device's channels [firstChannel, firstChannel + nChannels).
    int nChannels {};
    int firstChannel {};

    // Not serialized with the rest of the parameters.
    DeviceSelection selection {DeviceSelection::Device};
    EndpointId endpoint;

    MIRO_REFLECT(device, nChannels, firstChannel)
};

struct Flags
{
    bool nonInterleaved = true;
    bool minimizeLatency = false;
    bool hogDevice = false;

    MIRO_REFLECT(nonInterleaved, minimizeLatency, hogDevice)
};

struct StreamOptions
{
    Flags flags {};
    int numberOfBuffers {};
    std::string streamName {};
    int priority {};

    MIRO_REFLECT(flags, numberOfBuffers, streamName, priority)
};

// How much a voice-processing stream ducks other audio on the machine.
enum class OtherAudioDucking
{
    // The platform's own choice.
    Default,
    Minimum,
    Medium,
    Maximum
};

// Platform echo cancellation; Apple only, NOT_SUPPORTED elsewhere. See README.md.
struct VoiceProcessingOptions
{
    bool enabled = false;

    // Processing off, same route and latency: for A/B comparison.
    bool bypass = false;

    bool automaticGainControl = true;

    // Silences the output inside the unit, keeping the echo reference intact.
    bool muteOutput = false;

    OtherAudioDucking ducking = OtherAudioDucking::Default;

    MIRO_REFLECT(enabled, bypass, automaticGainControl, muteOutput, ducking)
};

// Measured from callback timing: a block a whole period late is a dropout.
enum class AudioCallbackStatus
{
    OK,
    InputOverflow,
    OutputUnderflow
};

// Device-initiated only: stops made through this library are not reported.
enum class DeviceNotification
{
    Started,
    Stopped,
    Rerouted,
    InterruptionBegan,

    // Restarting is the host's call.
    InterruptionEnded,

    Unlocked,

    // The system asks for playback to resume; autoRecover re-opens the stream.
    InterruptionEndedShouldResume,

    // In place of Stopped, once per start(), under DeviceLossPolicy::StopAndReport.
    DeviceLost
};

enum class DeviceLossPolicy
{
    // As DeviceManager::setAutoRecover says.
    Recover,

    // Never re-opened, never moved to another device, whatever setAutoRecover says.
    StopAndReport
};

int getNumChannels(const std::optional<StreamParameters>& params);

struct StreamConfig
{
    int getInputChannels() const;
    int getOutputChannels() const;

    std::optional<StreamParameters> input;
    std::optional<StreamParameters> output;

    int sampleRate {};
    int maxBlockSize = 0;
    std::optional<StreamOptions> options;

    // Not serialized with the rest of the config.
    VoiceProcessingOptions voiceProcessing;
    DeviceLossPolicy lossPolicy {DeviceLossPolicy::Recover};

    MIRO_REFLECT(input, output, sampleRate, maxBlockSize, options)
};

struct AudioCallbackInfo
{
    // Planar, referring to backend-owned scratch; allocation-free.
    Buffer getInput() const noexcept;
    Buffer getOutput() const noexcept;

    bool operator==(const AudioCallbackInfo& other) const;
    bool operator!=(const AudioCallbackInfo& other) const;

    int numInputs = 0;
    int numOutputs = 0;

    // Owned by the backend.
    float* const* inputChannels = nullptr;
    float* const* outputChannels = nullptr;
    int numSamples {};
    double streamTime {};
    AudioCallbackStatus status = AudioCallbackStatus::OK;

    int sampleRate = 0;
    int maxBlockSize = 0;
    int latency = 0;

    // Re-derive anything cached about the stream: its shape changed, or a reroute or
    // interruption happened since the last callback.
    bool dirty = false;
};

using Callback = std::function<void(AudioCallbackInfo&)>;
using NotificationCallback = std::function<void(DeviceNotification)>;
} // namespace MakeASound
