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

// The system audio API a device is reached through. The same hardware appears
// under each API the machine offers, with different latency and channel counts;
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
    // The web's audio on an AudioWorklet thread, where the executable is THREADS
    // and the page cross-origin isolated; WebAudio is the ScriptProcessor one.
    AudioWorklet
};

// Display spelling — "Core Audio", not "CoreAudio". Empty for Backend::Unknown.
std::string getBackendName(Backend backend);

// Matches both spellings — getBackendName's and the enumerator's — ignoring case,
// spaces and punctuation: "Core Audio", "coreaudio" and "core-audio" all match.
std::optional<Backend> getBackendFromName(std::string_view name);

struct DeviceInfo
{
    // Enumeration hands back a blank DeviceInfo when the machine has nothing to
    // offer, so anything building a config out of a default device has to ask first.
    bool isValid() const;

    // Asking a machine with speakers but no microphone for a duplex stream opens
    // neither side — the whole open fails on the half that isn't there.
    bool hasChannels(bool input) const;

    int id {};
    std::string name;

    // Ids are handed out per-API, so a DeviceInfo only means anything to the manager
    // that enumerated it — see DeviceManager::setBackend.
    Backend backend {Backend::Unknown};

    int outputChannels {};
    int inputChannels {};
    int duplexChannels {};
    bool isDefaultOutput {false};
    bool isDefaultInput {false};
    Vector<int> sampleRates;

    // What the device runs at now, not what it can run (sampleRates) or what we
    // would open it at (preferredSampleRate). A shared device moves whenever another
    // app moves it, so this is a snapshot from enumeration; falls back to preferred.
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

// Returned rather than thrown: a machine with no audio device, or one whose device
// is busy, is an ordinary desktop state, not something a host should have to catch.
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

    // The user has not granted microphone access. On Android a refused open the
    // host made also asks for it; with autoRecover on, the retry after a grant
    // starts the stream and the host hears Started.
    PERMISSION_DENIED
};

// A message fit to put in front of a user. Empty for NoError.
std::string getErrorMessage(Error error);

int getDefaultNumChannels(const DeviceInfo& info, bool input);
bool deviceSupportsSampleRate(const DeviceInfo& device, int rate);

// Prefers the output's preferred rate, then the input's, then the highest common
// rate, then output-only and input-only fallbacks.
int pickCompatibleSampleRate(const DeviceInfo& output, const DeviceInfo& input);

struct StreamParameters
{
    StreamParameters() = default;
    StreamParameters(const DeviceInfo& deviceToUse,
                     bool input,
                     int numChannels = -1,
                     int firstCh = 0);

    DeviceInfo device;

    // Uses the device's channels [firstChannel, firstChannel + nChannels), which is
    // how a stereo pair is picked out of a multi-channel interface.
    int nChannels {};
    int firstChannel {};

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

// How much a voice-processing stream turns down whatever else is playing on the
// machine while it runs. Apple's echo canceller ducks other audio by default.
enum class OtherAudioDucking
{
    // The platform's own choice.
    Default,
    Minimum,
    Medium,
    Maximum
};

// Echo cancellation, noise suppression and gain control on the microphone, done by
// the platform rather than by MakeASound. Off by default, and nothing about an
// ordinary stream changes when it is.
//
// Only Apple has it (a VoiceProcessingIO unit: macOS and iOS). Asking for it
// anywhere else fails the open with Error::NOT_SUPPORTED rather than quietly
// opening a stream without it: a caller that asked for echo cancellation and did
// not get it feeds its own output back into its input.
//
// A voice-processing stream is always duplex with one processed input channel,
// at whatever rate the config asks for (the platform converts). It needs an input
// side; the output side is optional and renders silence when absent. Block sizes
// vary from callback to callback, never past the config's maxBlockSize.
struct VoiceProcessingOptions
{
    bool enabled = false;

    // Runs the voice-processing unit with its processing turned off, for an A/B
    // comparison that keeps the same route and latency.
    bool bypass = false;

    bool automaticGainControl = true;

    // Silences the output inside the unit, which keeps the echo reference intact.
    bool muteOutput = false;

    OtherAudioDucking ducking = OtherAudioDucking::Default;

    MIRO_REFLECT(enabled, bypass, automaticGainControl, muteOutput, ducking)
};

// What the block that just arrived cost. miniaudio's data callback carries no status
// of its own, so this is measured: a block that arrives a whole period late means the
// deadline was missed and the OS filled the gap — with silence on the way out, or by
// dropping what it could not hand over on the way in.
enum class AudioCallbackStatus
{
    OK,
    InputOverflow,
    OutputUnderflow
};

// Something the device did on its own; stops made through this library are not
// reported. A Stopped or interrupted stream reports itself not running; with
// setAutoRecover on, a Stopped one is re-opened, and so is one whose interruption
// ends with InterruptionEndedShouldResume.
enum class DeviceNotification
{
    Started,
    Stopped,
    Rerouted,
    InterruptionBegan,

    // The interruption is over, but the system did not ask for playback to resume:
    // restarting is the host's call.
    InterruptionEnded,

    Unlocked,

    // The interruption is over and the system asks for playback to resume (iOS's
    // AVAudioSessionInterruptionOptionShouldResume).
    InterruptionEndedShouldResume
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

    // Off unless asked for; see VoiceProcessingOptions. Not reflected: it is the
    // app's runtime choice rather than a device setting, and leaving it out keeps
    // the files that serialize a StreamConfig (the standalone's settings) byte for
    // byte what earlier builds wrote and read.
    VoiceProcessingOptions voiceProcessing;

    MIRO_REFLECT(input, output, sampleRate, maxBlockSize, options)
};

struct AudioCallbackInfo
{
    // Referring Buffers over the backend's planar scratch, built per call, so
    // `auto out = info.getOutput()` costs nothing and allocates nothing. The
    // backend owns the interleaved<->planar conversion; callers only ever see
    // planar data.
    Buffer getInput() const noexcept;
    Buffer getOutput() const noexcept;

    bool operator==(const AudioCallbackInfo& other) const;
    bool operator!=(const AudioCallbackInfo& other) const;

    int numInputs = 0;
    int numOutputs = 0;

    // Per-channel pointer tables the backend owns; what getInput()/getOutput()
    // read through.
    float* const* inputChannels = nullptr;
    float* const* outputChannels = nullptr;
    int numSamples {};
    double streamTime {};
    AudioCallbackStatus status = AudioCallbackStatus::OK;

    int sampleRate = 0;
    int maxBlockSize = 0;
    int latency = 0;

    // "Re-derive whatever you cached about this stream." Raised when the shape
    // (channels, sample rate, block size) differs from the previous callback, and on
    // the first callback after a reroute or interruption, which leave it unchanged.
    bool dirty = false;
};

using Callback = std::function<void(AudioCallbackInfo&)>;
using NotificationCallback = std::function<void(DeviceNotification)>;
} // namespace MakeASound
