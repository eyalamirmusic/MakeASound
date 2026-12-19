#include "CustomBackend.h"

#include <emscripten/emscripten.h>
#include <emscripten/webaudio.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <vector>

// CustomBackend-WebAudioWorklet.js.
extern "C"
{
    int makeasound_worklet_is_supported();
    int makeasound_worklet_can_capture();
    void makeasound_worklet_connect(EMSCRIPTEN_WEBAUDIO_T context,
                                    EMSCRIPTEN_WEBAUDIO_T node,
                                    int capture);
    void makeasound_worklet_set_running(EMSCRIPTEN_WEBAUDIO_T context, int running);
    void makeasound_worklet_close(EMSCRIPTEN_WEBAUDIO_T context,
                                  EMSCRIPTEN_WEBAUDIO_T node,
                                  void* stream);
    void makeasound_worklet_report(const char* message);
    int makeasound_worklet_refused();
    void makeasound_worklet_fall_back(EMSCRIPTEN_WEBAUDIO_T context,
                                      void* stream,
                                      float* input,
                                      int inputChannels,
                                      float* output,
                                      int outputChannels,
                                      int quantum,
                                      int capture);
}

// Devices-Web.js: a temporary AudioContext's rate, 0 where there is none.
extern "C" int makeasound_web_sample_rate();

namespace MakeASound::MiniAudio
{
namespace WebAudioWorklet
{
// Must be a multiple of 16.
constexpr auto stackSize = 128 * 1024;

struct alignas(16) StackChunk
{
    std::byte bytes[16];
};

// Made and torn down on the page's thread; the audio thread touches it only in
// process().
struct Stream
{
    ma_device* device = nullptr;

    EMSCRIPTEN_WEBAUDIO_T context = 0;
    EMSCRIPTEN_WEBAUDIO_T node = 0;

    bool playback = false;
    bool capture = false;
    int playbackChannels = 0;
    int captureChannels = 0;
    int quantum = 0;

    std::vector<StackChunk> stack;
    std::vector<float> playbackFrames;
    std::vector<float> captureFrames;

    std::vector<float> fallbackInput;
    std::vector<float> fallbackOutput;

    bool pending = true;
    bool abandoned = false;

    std::atomic<bool> busy {false};
    std::atomic<bool> closing {false};
};

// Page's thread only.
std::vector<std::unique_ptr<Stream>>& getStreams()
{
    static auto streams = std::vector<std::unique_ptr<Stream>> {};
    return streams;
}

Stream* findStream(const ma_device* device)
{
    for (auto& stream: getStreams())
        if (stream->device == device)
            return stream.get();

    return nullptr;
}

void silence(int numOutputs, AudioSampleFrame* outputs) noexcept
{
    for (auto i = 0; i < numOutputs; ++i)
        std::fill_n(outputs[i].data,
                    outputs[i].numberOfChannels * outputs[i].samplesPerChannel,
                    0.0f);
}

void render(Stream& stream,
            int numInputs,
            const AudioSampleFrame* inputs,
            AudioSampleFrame* outputs,
            int frames) noexcept
{
    auto* captured = static_cast<float*>(nullptr);

    if (stream.capture)
    {
        captured = stream.captureFrames.data();

        auto available =
            numInputs > 0 && inputs[0].samplesPerChannel == frames
                ? std::min(inputs[0].numberOfChannels, stream.captureChannels)
                : 0;

        std::fill_n(captured, stream.captureChannels * frames, 0.0f);

        for (auto ch = 0; ch < available; ++ch)
        {
            const auto* source = inputs[0].data + ch * frames;

            for (auto frame = 0; frame < frames; ++frame)
                captured[frame * stream.captureChannels + ch] = source[frame];
        }
    }

    auto* played = stream.playback ? stream.playbackFrames.data() : nullptr;

    ma_device_handle_backend_data_callback(
        stream.device, played, captured, static_cast<ma_uint32>(frames));

    auto& output = outputs[0];
    auto written = played != nullptr
                       ? std::min(output.numberOfChannels, stream.playbackChannels)
                       : 0;

    for (auto ch = 0; ch < written; ++ch)
    {
        auto* destination = output.data + ch * frames;

        for (auto frame = 0; frame < frames; ++frame)
            destination[frame] = played[frame * stream.playbackChannels + ch];
    }

    std::fill(output.data + written * frames,
              output.data + output.numberOfChannels * frames,
              0.0f);
}

// Audio thread.
bool process(int numInputs,
             const AudioSampleFrame* inputs,
             int numOutputs,
             AudioSampleFrame* outputs,
             int,
             const AudioParamFrame*,
             void* userData) noexcept
{
    auto& stream = *static_cast<Stream*>(userData);

    stream.busy = true;

    auto frames = numOutputs > 0 ? outputs[0].samplesPerChannel : 0;
    auto live = !stream.closing
                && ma_device_get_state(stream.device) == ma_device_state_started
                && frames > 0 && frames <= stream.quantum
                && (!stream.playback || outputs[0].numberOfChannels > 0);

    if (live)
    {
        render(stream, numInputs, inputs, outputs, frames);

        for (auto i = 1; i < numOutputs; ++i)
            silence(1, outputs + i);
    }
    else
    {
        silence(numOutputs, outputs);
    }

    stream.busy = false;
    return true;
}

void close(Stream& stream)
{
    stream.device = nullptr;
    makeasound_worklet_close(stream.context, stream.node, &stream);
}

bool finishIfAbandoned(Stream& stream)
{
    if (!stream.abandoned)
        return false;

    close(stream);
    return true;
}

void fallBack(Stream& stream, const char* why)
{
    stream.pending = false;
    makeasound_worklet_report(why);

    stream.fallbackInput.resize(
        static_cast<size_t>(stream.quantum * stream.captureChannels));
    stream.fallbackOutput.resize(
        static_cast<size_t>(stream.quantum * std::max(stream.playbackChannels, 1)));

    makeasound_worklet_fall_back(stream.context,
                                 &stream,
                                 stream.fallbackInput.data(),
                                 stream.captureChannels,
                                 stream.fallbackOutput.data(),
                                 std::max(stream.playbackChannels, 1),
                                 stream.quantum,
                                 stream.capture ? 1 : 0);
}

void onProcessorCreated(EMSCRIPTEN_WEBAUDIO_T context, bool success, void* userData)
{
    auto& stream = *static_cast<Stream*>(userData);

    if (finishIfAbandoned(stream))
        return;

    if (!success)
        return fallBack(stream, "the AudioWorklet processor could not be created");

    auto outputChannels = stream.playback ? stream.playbackChannels : 1;

    auto options = EmscriptenAudioWorkletNodeCreateOptions {};
    options.numberOfInputs = stream.capture ? 1 : 0;
    options.numberOfOutputs = 1;
    options.outputChannelCounts = &outputChannels;

    if (stream.capture)
    {
        options.channelCount = static_cast<unsigned long>(stream.captureChannels);
        options.channelCountMode = WEBAUDIO_CHANNEL_COUNT_MODE_EXPLICIT;
        options.channelInterpretation = WEBAUDIO_CHANNEL_INTERPRETATION_SPEAKERS;
    }

    stream.node = emscripten_create_wasm_audio_worklet_node(
        context, "makeasound", &options, &process, &stream);

    makeasound_worklet_connect(context, stream.node, stream.capture ? 1 : 0);
    stream.pending = false;
}

void onThreadStarted(EMSCRIPTEN_WEBAUDIO_T context, bool success, void* userData)
{
    auto& stream = *static_cast<Stream*>(userData);

    if (finishIfAbandoned(stream))
        return;

    if (!success || makeasound_worklet_refused() != 0)
        return fallBack(stream, "the AudioWorklet could not be started");

    auto options = WebAudioWorkletProcessorCreateOptions {};
    options.name = "makeasound";

    emscripten_create_wasm_audio_worklet_processor_async(
        context, &options, &onProcessorCreated, &stream);
}

int getChannels(const ma_device_descriptor* descriptor)
{
    return descriptor->channels > 0 ? static_cast<int>(descriptor->channels) : 2;
}

void describe(ma_device_descriptor* descriptor, int channels, int rate, int quantum)
{
    descriptor->format = ma_format_f32;
    descriptor->channels = static_cast<ma_uint32>(channels);
    descriptor->sampleRate = static_cast<ma_uint32>(rate);
    ma_channel_map_init_standard(ma_standard_channel_map_webaudio,
                                 descriptor->channelMap,
                                 MA_MAX_CHANNELS,
                                 descriptor->channels);
    descriptor->periodSizeInFrames = static_cast<ma_uint32>(quantum);
    descriptor->periodCount = 1;
}

ma_result onContextInit(ma_context*, const ma_context_config*, ma_backend_callbacks*)
{
    return makeasound_worklet_is_supported() != 0 ? MA_SUCCESS : MA_NO_BACKEND;
}

ma_result onContextUninit(ma_context*)
{
    return MA_SUCCESS;
}

ma_result onContextEnumerateDevices(ma_context* context,
                                    ma_enum_devices_callback_proc callback,
                                    void* userData)
{
    auto info = ma_device_info {};
    std::strcpy(info.name, "Default Playback Device");
    info.isDefault = MA_TRUE;

    if (callback(context, ma_device_type_playback, &info, userData) == MA_FALSE)
        return MA_SUCCESS;

    if (makeasound_worklet_can_capture() != 0)
    {
        info = {};
        std::strcpy(info.name, "Default Capture Device");
        info.isDefault = MA_TRUE;
        callback(context, ma_device_type_capture, &info, userData);
    }

    return MA_SUCCESS;
}

ma_result onContextGetDeviceInfo(ma_context*,
                                 ma_device_type type,
                                 const ma_device_id*,
                                 ma_device_info* info)
{
    if (type == ma_device_type_capture && makeasound_worklet_can_capture() == 0)
        return MA_NO_DEVICE;

    static const auto sampleRate = makeasound_web_sample_rate();

    if (sampleRate <= 0)
        return MA_NO_DEVICE;

    *info = {};
    std::strcpy(info->name,
                type == ma_device_type_playback ? "Default Playback Device"
                                                : "Default Capture Device");
    info->isDefault = MA_TRUE;
    info->nativeDataFormatCount = 1;
    info->nativeDataFormats[0].format = ma_format_f32;
    info->nativeDataFormats[0].sampleRate = static_cast<ma_uint32>(sampleRate);

    return MA_SUCCESS;
}

ma_result onDeviceInit(ma_device* device,
                       const ma_device_config* config,
                       ma_device_descriptor* playback,
                       ma_device_descriptor* capture)
{
    auto type = config->deviceType;

    if (type == ma_device_type_loopback)
        return MA_DEVICE_TYPE_NOT_SUPPORTED;

    auto wantsPlayback =
        type == ma_device_type_playback || type == ma_device_type_duplex;
    auto wantsCapture =
        type == ma_device_type_capture || type == ma_device_type_duplex;

    if ((wantsPlayback && playback->shareMode == ma_share_mode_exclusive)
        || (wantsCapture && capture->shareMode == ma_share_mode_exclusive))
        return MA_SHARE_MODE_NOT_SUPPORTED;

    auto stream = std::make_unique<Stream>();
    stream->device = device;
    stream->playback = wantsPlayback;
    stream->capture = wantsCapture;

    auto attributes = EmscriptenWebAudioCreateAttributes {};
    attributes.latencyHint =
        config->performanceProfile == ma_performance_profile_conservative
            ? "playback"
            : "interactive";
    attributes.sampleRate =
        type == ma_device_type_playback ? playback->sampleRate : 0;
    attributes.renderSizeHint = AUDIO_CONTEXT_RENDER_SIZE_DEFAULT;

    stream->context = emscripten_create_audio_context(&attributes);

    if (stream->context == 0)
        return MA_FAILED_TO_INIT_BACKEND;

    auto rate = emscripten_audio_context_sample_rate(stream->context);
    stream->quantum = emscripten_audio_context_quantum_size(stream->context);

    if (wantsPlayback)
    {
        stream->playbackChannels = getChannels(playback);
        stream->playbackFrames.resize(
            static_cast<size_t>(stream->quantum * stream->playbackChannels));
        describe(playback, stream->playbackChannels, rate, stream->quantum);
    }

    if (wantsCapture)
    {
        stream->captureChannels = getChannels(capture);
        stream->captureFrames.resize(
            static_cast<size_t>(stream->quantum * stream->captureChannels));
        describe(capture, stream->captureChannels, rate, stream->quantum);
    }

    stream->stack.resize(stackSize / sizeof(StackChunk));

    auto* started = stream.get();
    getStreams().push_back(std::move(stream));

    emscripten_start_wasm_audio_worklet_thread_async(started->context,
                                                     started->stack.data(),
                                                     stackSize,
                                                     &onThreadStarted,
                                                     started);

    return MA_SUCCESS;
}

ma_result onDeviceUninit(ma_device* device)
{
    auto* stream = findStream(device);

    if (stream == nullptr)
        return MA_SUCCESS;

    stream->closing = true;

    while (stream->busy)
    {
    }

    if (stream->pending)
    {
        stream->device = nullptr;
        stream->abandoned = true;
        return MA_SUCCESS;
    }

    close(*stream);
    return MA_SUCCESS;
}

ma_result onDeviceStart(ma_device* device)
{
    if (auto* stream = findStream(device))
        makeasound_worklet_set_running(stream->context, 1);

    return MA_SUCCESS;
}

ma_result onDeviceStop(ma_device* device)
{
    if (auto* stream = findStream(device))
        makeasound_worklet_set_running(stream->context, 0);

    return MA_SUCCESS;
}
} // namespace WebAudioWorklet

Backend getCustomBackend()
{
    return Backend::AudioWorklet;
}

void setCustomBackend(ma_context_config& config)
{
    using namespace WebAudioWorklet;

    auto& callbacks = config.custom;
    callbacks.onContextInit = &onContextInit;
    callbacks.onContextUninit = &onContextUninit;
    callbacks.onContextEnumerateDevices = &onContextEnumerateDevices;
    callbacks.onContextGetDeviceInfo = &onContextGetDeviceInfo;
    callbacks.onDeviceInit = &onDeviceInit;
    callbacks.onDeviceUninit = &onDeviceUninit;
    callbacks.onDeviceStart = &onDeviceStart;
    callbacks.onDeviceStop = &onDeviceStop;
}

bool customBackendCallsBackPerPeriod()
{
    return true;
}

} // namespace MakeASound::MiniAudio

// From the JS ScriptProcessor fallback, on the page's thread.
extern "C" EMSCRIPTEN_KEEPALIVE void makeasound_worklet_render_fallback(void* opaque)
{
    using namespace MakeASound::MiniAudio::WebAudioWorklet;

    auto& stream = *static_cast<Stream*>(opaque);
    auto outputChannels = std::max(stream.playbackChannels, 1);

    auto input = AudioSampleFrame {
        stream.captureChannels, stream.quantum, stream.fallbackInput.data()};
    auto output = AudioSampleFrame {
        outputChannels, stream.quantum, stream.fallbackOutput.data()};

    process(stream.capture ? 1 : 0, &input, 1, &output, 0, nullptr, &stream);
}

// From JS once the stream's context has closed; frees the stream.
extern "C" EMSCRIPTEN_KEEPALIVE void makeasound_worklet_closed(void* closed)
{
    using namespace MakeASound::MiniAudio::WebAudioWorklet;

    auto& streams = getStreams();

    std::erase_if(streams,
                  [closed](const std::unique_ptr<Stream>& stream)
                  { return stream.get() == closed; });
}
