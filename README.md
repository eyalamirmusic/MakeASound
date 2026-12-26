# MakeASound

A C++20 library for platform-agnostic audio, MIDI and audio plugins.

## Features

**Audio devices** (`DeviceManager`, backed by [miniaudio](https://github.com/mackron/miniaudio))

- Every audio API the machine offers, selectable at runtime: Core Audio, WASAPI, DirectSound, WinMM, ALSA, PulseAudio, JACK, AAudio, OpenSL.
- Device enumeration, channel selection, sample rate and block size, latency queries.
- Automatic recovery when the OS stops a device (unplug, rate change), with a `dirty` flag on the callback.
- iOS audio session handling that follows the stream, with overrides.
- Errors are returned as values, never thrown.

**MIDI** (`MidiManager`)

- Core MIDI on macOS and iOS, WinMM on Windows, the ALSA sequencer on Linux. Elsewhere (Android, Emscripten), or with `-DMAKEASOUND_MIDI_BACKEND=Null`, a null backend: no ports, and every open fails with `SYSTEM_ERROR`.
- Input and output ports, plus virtual ports on Core MIDI and ALSA.
- Typed events (note, CC, pitch bend, aftertouch, program change, SysEx) with allocation-free conversion to and from bytes.
- Callback delivery, or a queue drained in the audio callback with sample-accurate offsets.

**Processing** (`MakeASoundCore`)

- A planar `Buffer` that owns or refers to memory, sliced by samples or channels without allocating.
- A `Processor` interface with buses and MIDI, run on a device stream by `Engine`.
- Real-time safe helpers: `SPSCQueue`, `Smoother`, `ScopedNoDenormals` and more.
- The core links no device backend, so DSP and plugin code can use it alone.

**Audio files** (`MakeASoundFiles`)

- WAV reading and writing (with RF64 and metadata chunks) and AIFF/AIFF-C reading and writing, over any `ByteSource` or `ByteSink`, on the core alone.
- PCM 8 to 32 bits and IEEE float 32 and 64 bits; AIFF writes big-endian PCM, or as AIFF-C little-endian 16-bit `sowt` and `fl32`/`fl64` floats.
- Opt-in (`MAKEASOUND_BUILD_FLAC`): FLAC reading at 4 to 32 bits and writing at 16 or 24.

**Convolution** (`MakeASoundConvolution`)

- An `IRPlayer` that convolves mono or stereo audio with an impulse response, without latency, loaded from WAV, AIFF or (opt-in, `MAKEASOUND_BUILD_FLAC`) FLAC.
- A new response is resampled on a background thread and crossfaded in while audio runs.

**Sample playback** (`MSampler`)

- Decoded, shareable `Sample`s, loaded from WAV, AIFF or (opt-in, `MAKEASOUND_BUILD_OGG_VORBIS` and `MAKEASOUND_BUILD_FLAC`) Ogg Vorbis and FLAC bytes in memory or any `ByteSource`, and always freed on the message thread (`makeMessageThreadPtr`).
- A game-style `Mixer` processor: a looping, pausable music voice and a pool of one-shot sound voices, with master, music and sound volumes.
- Controlled from the game thread through a lock-free queue. Volume changes are smoothed and stops are faded. Samples at other rates are resampled.

**Speech to text** (`MakeASoundSpeech`)

- A `Speech::Recognizer` with partial and final transcripts, through Apple's Speech framework on iOS and macOS. Elsewhere the same calls answer "unsupported".
- It listens through MakeASound's own input stream and audio session, or to blocks your stream passes in through a lock-free `AudioFeed`.

**Plugins** (`MakeASoundPlugin`): write a plugin once and build it as:

| Format | Platforms |
| --- | --- |
| Standalone app | macOS, Windows, Linux, iOS, Android, web (Emscripten) |
| VST3 | macOS, Windows, Linux |
| AU v2 | macOS |
| AUv3 | iOS |
| AAX (opt-in, `-DMAKEASOUND_BUILD_AAX=ON`) | macOS, Windows x64 |
| CLAP (opt-in, `-DMAKEASOUND_BUILD_CLAP=ON`) | macOS, Windows, Linux |

- Parameters declared in nested groups, with stable host ids and automation in every format.
- Versioned JSON state for presets and sessions.
- Sample-accurate MIDI and parameter automation (VST3, AU and AUv3; AAX to the buffer), host bypass.
- Custom editors with a size policy (min, max, aspect ratio), or a generic parameter editor.
- A standalone app with device and MIDI settings, a computer keyboard, and settings kept across launches, or a windowless host for an app of your own.
- Compatibility profiles that keep the parameter ids and state of plugins ported from JUCE or Tamber Plug.
- Example plugins pass Stressor at strictness 10, `auval -strict` and Avid's AAX Validator.

**Hosting** (`MakeASoundHosting`, macOS, Windows and Linux)

- Scans VST3 plugins and Audio Units out of process into a plugin database.
- Loads and runs them, with their editors (on Linux in an X11 window: `EACP_WINDOW_SYSTEM=x11`). See [Docs/Hosting.md](Docs/Hosting.md) and [Docs/PluginScanning.md](Docs/PluginScanning.md).

**Tools**

- `Stressor` validates VST3, CLAP and Audio Unit plugins with its own tests, each in a worker process, plus auval as a job of the same run. Steinberg's VST 3 validator runs as one more job only when asked for (`--external auval,vst3validator`), in a build with `MAKEASOUND_BUILD_VST3_VALIDATOR` (on by default, as Stressor ships; it fetches the SDK's validator sources and links them into Stressor, which runs them in a worker process; `-DMAKEASOUND_BUILD_VST3_VALIDATOR=OFF` skips the fetch). On macOS Stressor is an app bundle that stays off the Dock. Its name, identifier (`com.makeasound.stressor`), company and version (the project's `VERSION`) are stamped into the binary (the bundle's Info.plist on macOS, a VERSIONINFO resource on Windows) and written at configure time to `<build>/Tools/Stressor/StressorRelease.json` for deploy tools.
- `AUv3Probe` loads AUv3 extensions in the iOS simulator.

## Requirements

- CMake 3.31+ and a C++20 compiler.
- macOS 11+, iOS 15+, Android 13+ (API 33, arm64-v8a), Windows (x64 and ARM64), Linux, or the web (Emscripten).
- Linux needs `libasound2-dev`, plus the graphics and libcurl dev packages listed in `.github/workflows/ci.yml`.

Dependencies are fetched by [CPM.cmake](CMake/CPM.cmake) at configure time.

## Build

```bash
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure

./build/Apps/Example/Example      # streams white noise for 2 seconds
./build/Apps/MidiDemo/MidiDemo    # opens virtual MIDI ports and sends notes
./build/Tools/Stressor/Stressor build/VST3 build/CLAP   # CLAP with -DMAKEASOUND_BUILD_CLAP=ON
./build/Tools/Stressor/Stressor.app/Contents/MacOS/Stressor build/VST3 build/CLAP   # on macOS
```

Plug-in builds are copied into the user's plug-in folder; pass `-DMAKEASOUND_INSTALL_PLUGINS=OFF` to skip that.

For iOS:

```bash
cmake -S . -B build-ios -G Ninja -DCMAKE_SYSTEM_NAME=iOS \
      -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
      -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
cmake --build build-ios
```

A signed device build, and an archive to export from, is made with the Xcode
generator and needs `MAKEASOUND_IOS_TEAM`, the Apple development team id each
standalone app and its AUv3 extension sign with (automatic signing). Without it
they are signed ad hoc for the simulator and not signed at all for a device;
`CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM` alone does not turn device signing on.

```bash
cmake -S . -B build-ios-xcode -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
      -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DMAKEASOUND_IOS_TEAM=<team id>
xcodebuild archive -project build-ios-xcode/MakeASound.xcodeproj \
      -scheme Gain-Standalone -configuration Release \
      -destination generic/platform=iOS -archivePath build-ios-xcode/Gain.xcarchive
```

The archive holds the app in `Products/Applications`, its extension embedded.

For Android (arm64-v8a, API 33+), with the SDK and an NDK installed (Android
Studio's SDK Manager). The NDK is the newest in `$ANDROID_HOME`, or the one
`-DEACP_ANDROID_NDK_VERSION` names:

```bash
cmake -S . -B build-android -G Ninja -DCMAKE_SYSTEM_NAME=Android \
      -DMAKEASOUND_INSTALL_PLUGINS=OFF
cmake --build build-android
cd build-android/AndroidStudio && ./gradlew :Gain-Standalone:assembleDebug
```

The standalone app is the only format there: each `-Standalone` is a module in
`build-android/AndroidStudio`, a Gradle project to open in Android Studio or run
from the terminal (`installDebug` puts it on a device). Its manifest asks for
`RECORD_AUDIO` unless the plugin passes `NO_AUDIO_INPUT`, and the app asks for
the permission when it first opens an input. MIDI is the null backend.

For the web (WebAssembly through Emscripten), with emsdk active:

```bash
emcmake cmake -S . -B build-wasm -G Ninja -DMAKEASOUND_INSTALL_PLUGINS=OFF
cmake --build build-wasm
ctest --test-dir build-wasm --output-on-failure
```

The standalone app is the only format, each `-Standalone` a `.js` with an
`.html` page beside it (`<target>-run` opens it). It is single-threaded, as eacp
is on the web: audio is miniaudio's Web Audio backend (a ScriptProcessor, on the
page's thread) and MIDI is the null backend. Hosting, the validator, the
console demo apps and the allocation suites are left out. The tests run under
node; the ones that wait in eacp's loop need JSPI, which is node 25 or later
(eacp's `EACP_WEB_TEST_NODE`; `"<node>;--experimental-wasm-jspi"` for node 24).
`MakeASoundTests` is built but not run as a whole, since node has no audio
device: run its other groups with `--test-group`.

An executable that is eacp `THREADS` (`eacp_web_executable(<target> THREADS)`,
which links `-pthread` and sets `EACP_WEB_THREADS`; a standalone through
`makeasound_add_plugin(... WEB_THREADS)`) also gets an AudioWorklet
backend, `Backend::AudioWorklet`: the audio runs off the page's thread, on
Emscripten's Wasm Audio Worklets. The device library links it into such
executables only (`MakeASoundWebAudioWorklet`'s objects and `-sAUDIO_WORKLET`,
`Lib/Devices.cmake`), so the libraries stay one build for both kinds, relying
on eacp's `EACP_WEB_ATOMICS` (default ON), which this tree turns on for its
dependencies too. The backend is picked at run time. With no backend named,
the AudioWorklet is tried first, where the page is cross-origin isolated and
the browser has AudioWorklets, and miniaudio's ScriptProcessor (`Backend::WebAudio`)
follows as its fallback, as it is the only Web Audio backend of a one-thread
executable. A worklet that fails to start once its stream has opened hands the
stream to a ScriptProcessor on the same context. `DeviceManager::setBackend`
names one of the two. A `THREADS` executable needs a `SharedArrayBuffer`, so it
loads only from a page served with

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

(eacp's `<target>-run` serves it so). The stream's callback then runs on the
worklet thread, one Web Audio render quantum (128 frames) at a time, and must
be allocation- and lock-free, as on any other platform. A stream opens at once
and its worklet starts asynchronously, so nothing waits for the page's loop
(miniaudio's own worklet support spins in `emscripten_sleep`, which needs
ASYNCIFY). A stream started before then plays once the worklet is up. The
microphone is asked for without the browser's echo cancellation, noise
suppression or gain control. A worklet's scope has no `performance.now()`, so
`std::chrono::steady_clock` throws there. Audio-thread code reads time through
`MakeASound::steadyNowUs()` (`Common/Clock.h`), which works in both. Under
node, which has no AudioContext, neither comes up and, miniaudio having no null
backend on the web, the device library has no backend (`WebAudioBackendTests`,
built with and without threads). Where eacp finds a
Chrome, `Tests/WebAudioWorklet` plays silence through each backend in headless
Chrome, muted, served cross-origin isolated by `Serve.mjs`.

Main options: `MAKEASOUND_BUILD_DEVICES`, `MAKEASOUND_MIDI_BACKEND` (`Auto` or `Null`), `MAKEASOUND_BUILD_SPEECH`, `MAKEASOUND_BUILD_PLUGIN`, `MAKEASOUND_BUILD_HOSTING`, `MAKEASOUND_BUILD_VALIDATOR`, `MAKEASOUND_BUILD_VST3_VALIDATOR`, `MAKEASOUND_BUILD_AAX`, `MAKEASOUND_BUILD_CLAP`, `MAKEASOUND_INSTALL_PLUGINS`, `MAKEASOUND_IOS_TEAM`.

## Using it in your project

```cmake
include(FetchContent)

FetchContent_Declare(MakeASound
        GIT_REPOSITORY https://github.com/eyalamirmusic/MakeASound.git
        GIT_TAG main)
FetchContent_MakeAvailable(MakeASound)

target_link_libraries(MyApp PRIVATE MakeASound)
```

Set options before `FetchContent_MakeAvailable`. For the core alone, with no device backend:

```cmake
set(MAKEASOUND_BUILD_DEVICES OFF)
FetchContent_MakeAvailable(MakeASound)

target_link_libraries(MyDSP PRIVATE MakeASound::Core)   # <MakeASound/MakeASoundCore.h>
```

For plugins, set `MAKEASOUND_BUILD_PLUGIN` on and link `MakeASoundPlugin`.

## Audio

```cpp
#include <MakeASound/MakeASound.h>
#include <cmath>
#include <numbers>

namespace MS = MakeASound;

auto manager = MS::DeviceManager {};
auto config = manager.getDefaultOutputConfig();
auto phase = 0.f;

auto error = manager.start(
    config,
    [&](MS::AudioCallbackInfo& info)
    {
        auto delta = 440.f / static_cast<float>(info.sampleRate);

        for (auto i = 0; i < info.numSamples; ++i)
        {
            auto value = std::sin(phase * 2.f * std::numbers::pi_v<float>) * 0.1f;

            for (auto channel: info.getOutput())
                channel[i] = value;

            phase += delta;

            if (phase >= 1.f)
                phase -= 1.f;
        }
    });

if (error != MS::Error::NoError)
    std::cout << MS::getErrorMessage(error) << '\n';
```

Buffers slice without allocating:

```cpp
auto output = info.getOutput();
output.getSubBuffer(0, event.sampleOffset).clear();
output.getChannelSubset(2, 2).applyGain(0.5f);
```

### Picking a device

```cpp
for (auto& device: manager.getDevices())
    std::cout << device.id << ": " << device.name
              << " (" << MS::getBackendName(device.backend) << ")\n";

config.output = MS::StreamParameters {device, false};      // all channels
config.output = MS::StreamParameters {device, false, 2, 2}; // channels 3-4
config.sampleRate = 48000;
config.maxBlockSize = 256;

manager.setConfig(config);
```

### Reacting to the device

```cpp
for (auto notification: manager.drainNotifications())  // from a UI timer
    updateUI(notification);

manager.setAutoRecover(false); // own the "device lost" decision yourself
```

### The audio session (iOS)

```cpp
auto session = MS::SessionConfig {};
session.options.mixWithOthers = true;
session.category = MS::SessionCategory::Ambient;  // unset follows the stream

manager.setSessionConfig(session);
manager.start(manager.getDefaultOutputConfig(), callback);
```

Every open stream holds the session, and only the last one to close deactivates it, so an app can run more than one `DeviceManager` at once. `makeRecordingSessionConfig(getSessionState())` is the session for a second stream that records beside a running one. It keeps the category if it can already record. Otherwise it switches to `PlayAndRecord`, keeping the running stream's options, mode, rate and block size.

## MIDI

Callback mode fires on the platform's MIDI thread:

```cpp
namespace MIDI = MakeASound::MIDI;

auto midi = MS::MidiManager {};

for (auto& port: midi.getInputPorts())
    std::cout << port.id << ": " << port.name << '\n';

midi.openInput(portId,
               [](const MS::MidiMessage& message)
               {
                   auto size = static_cast<int>(message.bytes.size());

                   if (auto event = MIDI::convertMidi(message.bytes.data(), size))
                       std::cout << MIDI::toString(*event) << '\n';
               });

midi.sendMessage(MIDI::Event::noteOn(0, 60, 100.f / 127.f));
```

Queue mode lets an audio callback drain events with sample offsets resolved:

```cpp
auto sync = MS::MidiBlockSync {};
midi.openInput(portId); // no callback: queue mode

manager.start(config,
              [&](MS::AudioCallbackInfo& info)
              {
                  if (info.dirty)
                      sync.reset();

                  sync.drainForBlock(midi, info.numSamples, info.sampleRate);

                  for (auto& in: sync.events())
                      synth.handle(in.event); // sampleOffset is within this block
              });
```

## Processors

```cpp
struct Gain : MS::Processor
{
    void prepare(const MS::ProcessSpec&) override {}

    void process(MS::ProcessContext& ctx) noexcept override
    {
        auto& out = ctx.mainOutput();
        out.copyFrom(ctx.mainInput());
        out.applyGain(0.5f);
    }
};

auto devices = MS::DeviceManager {};
auto midi = MS::MidiManager {};
auto engine = MS::Engine {devices, midi};
auto gain = Gain {};

engine.start(devices.getDefaultDuplexConfig(), gain);
```

## Audio files

`MakeASoundFiles` (alias `MakeASound::Files`, umbrella `<MakeASound/Files/MakeASoundFiles.h>`) reads and writes audio files through `ByteSource`/`ByteSink`: memory (`MemorySource`, `MemorySink`), files (`FileSource`, `FileSink`) or a stream of your own. `WavReader` and `AiffReader` decode to float or full-scale int32 without allocating. `WavWriter` and `AiffWriter` take the same shape: `open()` writes a valid empty file, `write()`/`writeInt32()` append frames, and `finish()` (or the destructor) patches the sizes into the header. Both take a `Files::BitDepth` (`pcm8` to `pcm32`, `float32`, `float64`). `AiffWriter` stores the sample rate exactly, as the 80-bit extended number AIFF uses, writes plain AIFF for PCM unless `littleEndian` asks for AIFF-C `sowt` (16-bit only, the one width Core Audio reads it at), and AIFF-C `fl32`/`fl64` for floats; it refuses a write that would take the file past AIFF's 32-bit sizes. It writes no metadata chunks yet.

```cpp
auto sink = MS::Files::MemorySink {};
auto writer = MS::Files::AiffWriter {};
auto options = MS::Files::AiffWriterOptions {};
options.sampleRate = 48000.0;
options.numChannels = 2;
options.bitDepth = MS::Files::BitDepth::pcm24;

writer.open(sink, options);
writer.write(channelPointers, numFrames);   // const float* const*
writer.finish();
```

`-DMAKEASOUND_BUILD_FLAC=ON` (default OFF) fetches libFLAC (BSD-3-Clause) and adds `Files::FlacReader` and `Files::FlacWriter`, in the same shape. Include `FlacReader.h` and `FlacWriter.h` directly, since the umbrella leaves them out. `FlacWriter` takes `pcm16` or `pcm24`, and a `compressionLevel` from 0 to 8.

## Sample playback

`MSampler` (alias `MakeASound::MSampler`, namespace `MS::MSampler`, umbrella `<MakeASound/MSampler/MSampler.h>`) plays decoded samples for a game. It links the core and `MakeASoundFiles`, and uses the core's eacp-core for the message thread (`-DMAKEASOUND_BUILD_MSAMPLER=OFF` leaves it out). The `Mixer` is a `Processor`, so `Engine` runs it, or a device callback can call `render(buffer)` itself.

`loadWav` and `loadAiff` are always there. `-DMAKEASOUND_BUILD_OGG_VORBIS=ON` (default OFF) fetches stb_vorbis (public domain) and adds `Files::OggVorbisReader` and a working `loadOggVorbis`; without it `loadOggVorbis` is still declared and loads nothing, and `canLoadOggVorbis()` says which build this is. `loadFlac` and `canLoadFlac()` work the same way with `-DMAKEASOUND_BUILD_FLAC=ON`, the default when MakeASound is the top-level project and OFF when it is a dependency. `loadAudioFile` takes bytes starting with an Ogg page (`OggS`) as Ogg Vorbis, bytes starting with `fLaC` as FLAC, and anything else as WAV, then AIFF.

```cpp
#include <MakeASound/MakeASound.h>
#include <MakeASound/MSampler/MSampler.h>

auto mixer = MS::MSampler::Mixer {};   // 8 sound voices; see MixerOptions
engine.start(devices.getDefaultOutputConfig(), mixer);

// Message thread, at load time: WAV bytes embedded in the binary.
auto theme = MS::MSampler::loadWav(themeBytes);   // SamplePtr, null on failure
auto jump = MS::MSampler::loadWav(jumpBytes);

mixer.playMusic(theme);          // loops by default
mixer.play(jump, 0.8f);          // a one-shot at 0.8 gain
mixer.pauseMusic();
mixer.resumeMusic();
mixer.setMusicVolume(0.5f);      // glides there, no zipper noise
```

- **Threads.** Every control call comes from one thread (the queue has a single producer). None of them allocates, and each returns `false` when the command queue is full. The audio thread applies the queued commands at the start of each block. It never allocates, locks or frees.
- **Sample lifetime.** `SamplePtr` is a `std::shared_ptr<const Sample>`, and every sample is made through `makeSample()` (which `loadWav` and the other loaders call). That registers it with a process-wide reaper, as `makeMessageThreadPtr<T>()` does for any type. The reaper keeps one reference of its own, so the queued command and the voice playing the sample hold ordinary copies, and dropping one on the audio thread is only an atomic decrement. While anything is registered, a pass on the message thread (an eacp `callAfter`) runs a few times a second and frees each sample that only the reaper still holds; an idle reaper schedules nothing. The game can drop its own `SamplePtr` as soon as it has played the sample, and a sample is only ever freed on the message thread. Never make a sample on the audio thread: registering locks and allocates. `reapMessageThreadPtrsNow()` runs a pass at once.
- **Voices.** One music voice, and `MixerOptions::numSoundVoices` one-shot voices (default 8, up to 64). When every sound voice is busy, `VoiceStealing::Oldest` (the default) fades out the sound that started first and plays the new one. `VoiceStealing::None` drops the new sound instead. Stops, steals, pauses and resumes fade over `fadeSeconds` (5 ms by default). A new `playMusic` fades the old music out.
- **Channels and rates.** A mono sample plays on both channels of a stereo output. A stereo sample passes through. A mono output gets the average of the sample's channels. Any output channel beyond the first two stays silent for a mono sample. Samples at a rate other than the device's are resampled with linear interpolation, and a loop interpolates across its seam.

## Speech to text

`MakeASoundSpeech` (alias `MakeASound::Speech`, namespace `MS::Speech`, umbrella `<MakeASound/Speech/MakeASoundSpeech.h>`) turns speech into text. It runs on `SFSpeechRecognizer` on iOS and macOS. It links the device library, and on Apple the Speech and AVFoundation frameworks (`-DMAKEASOUND_BUILD_SPEECH=OFF` leaves it out). On Windows, Linux, Android and the web every call exists: `isSupported()` is false, and every session ends with `ErrorCode::Unsupported`.

```cpp
#include <MakeASound/Speech/MakeASoundSpeech.h>

auto recognizer = MS::Speech::Recognizer {};
recognizer.onTranscript = [](const MS::Speech::Transcript& t) { show(t.text); };
recognizer.onError = [](const MS::Speech::Error& e) { show(e.message); };
recognizer.onEnded = [] { showSpeakButton(); };

// The first time, from a button: asks for speech recognition, then the microphone.
MS::Speech::requestAuthorization(MS::Speech::AudioInput::Microphone,
                                 [&](MS::Speech::Authorization) { recognizer.start(); });

recognizer.stop();     // the final transcript, then onEnded
recognizer.cancel();   // nothing more, not even onEnded
```

- **Threads.** Callbacks run on the main thread, on a later turn of the event loop. A session gives zero or more `onTranscript` (the last `isFinal` when the platform got that far), then at most one `onError`, then exactly one `onEnded`. `cancel()` and destroying the `Recognizer` silence the session. `start()` never asks for authorization: a session started without it ends with `NotAuthorized`.
- **Info.plist.** `NSSpeechRecognitionUsageDescription` always, and `NSMicrophoneUsageDescription` for `AudioInput::Microphone` (`eacp_add_plist_entries`). A sandboxed macOS app also needs `com.apple.security.device.audio-input`. The system ends an app that asks without them, so they are checked first. Without them `isSupported()` is false, nothing is asked, and a session ends with `MissingUsageDescription`.
- **The microphone** (`AudioInput::Microphone`) is a `DeviceManager` input stream on the default input device, never an audio engine of the recognizer's own. On iOS its session follows `RecognitionOptions::audioSession`. `ConfigureIfNeeded` opens it in `makeRecordingSessionConfig(getSessionState())`, and afterwards gives a session that another stream still holds its category back. `LeaveAlone` ends the session with `AudioSession` when the category cannot record. Switching the category is a route change the app's own streams see. An app that already records should use the next point.
- **Your own stream** (`AudioInput::AppProvided`): pass its input to an `AudioFeed`. `push()` is called from the audio callback; it mixes the block to mono into a lock-free queue, never locking or allocating. A message-thread timer hands what arrived to `Recognizer::appendAudio`. The session and the microphone are left alone.

```cpp
auto feed = MS::Speech::AudioFeed {recognizer};
auto options = MS::Speech::RecognitionOptions {.input = MS::Speech::AudioInput::AppProvided};
recognizer.start(options);

devices.start(devices.getDefaultDuplexConfig(),
              [&](MS::AudioCallbackInfo& info)
              {
                  feed.push(info.getInput(), info.sampleRate);
                  // ...the app's own processing
              });
```

`Apps/SpeechProbe` is the recognizer by hand: a Speak button and a text field that fills as you talk.

## Plugins

```cpp
#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace MS = MakeASound;

struct GainParams : MS::ParameterGroup
{
    GainParams() { add(gain, bypass); }

    MS::DecibelParam gain {"Gain", -60.f, 12.f, 0.f, {.versionHint = 1}};
    MS::BoolParam bypass {"Bypass", false, {.bypass = true, .versionHint = 1}};
};

struct GainPlugin : MS::StatePlugin<MS::State<GainParams>>
{
    std::string_view name() const override { return "Gain"; }

    void prepare(const MS::ProcessSpec&) override {}

    void process(MS::ProcessContext& ctx) noexcept override
    {
        if (!params.bypass.isOn())
            ctx.mainOutput().applyGain(params.gain.gain());
    }
};

namespace MakeASound
{
ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "Me";
    module.manufacturerCode = "MeMe";
    module.plugins.add({.name = "Gain",
                        .pluginCode = "Gain",
                        .create = [] { return EA::makeOwned<GainPlugin>(); }});
    return module;
}
} // namespace MakeASound
```

One CMake call builds every format; a format the platform can't build is skipped:

```cmake
makeasound_add_plugin(Gain
        FORMATS Standalone VST3 AU AUv3 AAX
        OUTPUT_NAME "MakeASound Gain"
        SOURCES GainPlugin.cpp)
```

`Plugins/Gain` and `Plugins/Synth` are complete examples. `Plugins/ConvolutionReverb` (built with `MAKEASOUND_BUILD_FLAC`) adds an editor of its own, embedded resources and state besides the parameters.

### Editors

`createEditor()` returns a custom editor, or nothing for the generic one:

```cpp
struct MyEditor : MS::Editor
{
    eacp::Graphics::View& view() override;   // built on first call

    MS::EditorSize initialSize() const override { return {600, 400}; }

    MS::EditorConstraints constraints() const override
    {
        return {.resizable = true,
                .minimum = {450, 300},
                .maximum = {1200, 800},
                .aspectRatio = {3, 2}};
    }
};

MS::OwningPointer<MS::Editor> MyPlugin::createEditor()
{
    return EA::makeOwned<MyEditor>();
}
```

### A standalone app of your own

Replace the default standalone app with your own sources, built on the windowless `StandaloneHost` (see `Plugins/GainApp`):

```cmake
makeasound_add_plugin(GainApp
        FORMATS Standalone
        OUTPUT_NAME "MakeASound Gain App"
        SOURCES ../Gain/GainPlugin.cpp
        STANDALONE_SOURCES GainApp.cpp)
```

## License

MIT; see [LICENSE](LICENSE). The vendored VST3 SDK is MIT, and Apple's AudioUnitSDK (fetched for AU on macOS) is Apache-2.0. libFLAC is fetched only with `MAKEASOUND_BUILD_FLAC` and is BSD-3-Clause, so a binary built with it must reproduce libFLAC's copyright notice. Avid's AAX SDK is fetched only with `MAKEASOUND_BUILD_AAX` and is GPLv3 unless you hold Avid's license agreement, so an AAX binary built with it is too.
