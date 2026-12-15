# CLAUDE.md

Guidance for Claude Code in this repository. It is deliberately short: it lists what you need every session and the traps the code doesn't make obvious. For detail, read the code and `README.md`. Comments in the headers are the reference.

## Project

MakeASound is a C++20 library for platform-agnostic audio, MIDI and audio plugins.

- **`MakeASoundCore`** (alias `MakeASound::Core`; `Audio/`, `Common/`, `Realtime/`, and `MIDI.h`, `MidiFile.h`, `MidiInfo.h`, `MidiParser.h` from `MIDI/`; umbrella `MakeASoundCore.h`): the audio and MIDI vocabulary and the processing types. It links only Miro and eacp-core, both PUBLIC, so eacp is always fetched; `Common/FilePath.h` brings `eacp::FilePath` into `MakeASound` as `FilePath`, the library's path type. It includes no `Devices/` header and links no miniaudio and no platform audio or MIDI framework; `MakeASoundCoreTests` links it alone and `Tests/CMakeLists.txt` fails the configure if its link closure names a backend.
- **`MakeASound`** (alias `MakeASound::Devices`; `Lib/Devices.cmake`; `Devices/`, the backends, the rest of `MIDI/`, `UI/`): `DeviceManager` (audio, backed by miniaudio), `MidiManager` (Core MIDI, WinMM or ALSA sequencer, chosen per platform; the null backend in `NullMIDI/` elsewhere, or everywhere with `MAKEASOUND_MIDI_BACKEND=Null`) and `Engine` (with a `MidiManager`, or with none for an output-only host), over the core, which it links `PUBLIC`. Each façade hides its backend behind a pimpl, and no backend type reaches a public header. Built only with `MAKEASOUND_BUILD_DEVICES` (default on); off, miniaudio is not fetched and the apps, the standalone format and `MakeASoundTests` are skipped.
- **`MakeASoundFiles`** (alias `MakeASound::Files`; `Files/`, umbrella `Files/MakeASoundFiles.h`): WAV and AIFF/AIFF-C reading and writing over `ByteSource`/`ByteSink`, on the core alone. The readers share `FrameReading.h`, the writers `FrameWriting.h` (the sample encoders, named by FrameReading's `Encoding`, and a byte-order `ByteBuilder`); `BitDepth` is in `BitDepth.h`. `Tests/FilesWavWriterTests.cpp` and `FilesAiffWriterTests.cpp` pin written files by size and FNV-1a hash: a hash change is a change to every file those writers produce.
- **`MakeASoundDSP`** (`DSP/`): an optional DSP library over the core. Today it holds `TestSynth`.
- **`MSampler`** (alias `MakeASound::MSampler`; `MSampler/`, namespace `MakeASound::MSampler`, umbrella `MSampler/MSampler.h`): sample playback for games over the core and `MakeASoundFiles`, with no device backend, and eacp-core through the core (`MAKEASOUND_BUILD_MSAMPLER`, default ON). It holds `makeMessageThreadPtr` (Plug's MessageThreadPtr: a reaper holds a reference to every tracked object and frees each one once its `use_count()` is 1, in message-thread passes scheduled with eacp's `callAfter` only while something is tracked, so nothing repeats to keep a web runtime alive), `Sample` (immutable planar float, shared as `SamplePtr`; only `makeSample()` can make one, so every sample is tracked), the WAV/AIFF loaders and the Ogg Vorbis one (`MAKEASOUND_BUILD_OGG_VORBIS`, default OFF: off, stb_vorbis is not fetched, `Files::OggVorbisReader` is not built, and `SampleLoadingOggVorbis-Off.cpp` makes `loadOggVorbis` load nothing), `SampleVoice`, and `Mixer` (a `Processor` with one music voice and N one-shot voices, controlled from one game thread through an `SPSCQueue`, whose `pop()` moves the item out). Commands and voices hold `SamplePtr`s directly, so the audio thread's drop is never the last one. `MSamplerTests` renders it offline and pumps eacp's loop for the lifetime cases. `MSamplerPlayer` (alias `MakeASound::MSamplerPlayer`; `MSampler/Player.h`, outside the umbrella) is the Mixer on the default output device: a `DeviceManager`, an `Engine` with no MIDI and the `Mixer`, plus an eacp timer that grants the Engine's restart requests. It exists only where the device library does, so MSampler stays device-free; its cases join `MSamplerTests` there.
- **`MakeASoundSpeech`** (alias `MakeASound::Speech`; `Speech/`, namespace `MakeASound::Speech`, umbrella `Speech/MakeASoundSpeech.h`; `MAKEASOUND_BUILD_SPEECH`, default ON, needs the device library): speech to text. `Speech.cpp` keeps the `Recognizer`'s callback rules for every backend: reports move to the main thread, and stale ones are dropped. Its sessions come from an injectable `Detail::SessionFactory`, which is how `Tests/SpeechTests.cpp` scripts them. The backend is `Speech-Apple.mm` (SFSpeechRecognizer, fed mono `AVAudioPCMBuffer`s) or `Speech-Default.cpp` (every session ends `Unsupported`). The microphone is `MicrophoneInput`: a `DeviceManager` input stream in `makeRecordingSessionConfig`'s session, its blocks crossing an `AudioFeed`. It never uses an `AVAudioEngine`, nor touches `AVAudioSession` directly. Nothing may ask the user for anything without the Info.plist usage key, so the tests never prompt.
- **`MakeASoundPlugin`** (`Plugin/`): the SDK-free plugin core, over the core rather than the device library: `Plugin` (with JUCE's program API, `numPrograms()`/`setCurrentProgram()`, published by the VST3, AU and CLAP adapters), `StatePlugin`, parameters, state, `PluginWrapper` (the per-block pipeline every format shares) and `Compat/` (readers for state that JUCE builds saved). Of the formats only `MakeASoundStandaloneCore` links `MakeASound`.
- **Formats on top:** Standalone (`StandaloneCore` with no window, plus `Standalone` with windows; its File menu, built in `AppCommands.cpp`, is eacp's menu bar, drawn in the window on Linux), VST3 (vendored SDK), AU v2 (macOS, fetched AudioUnitSDK), AUv3 (Apple, no SDK), AAX (macOS and Windows x64, opt-in through `MAKEASOUND_BUILD_AAX`), CLAP (desktop, fetched free-audio/clap headers, opt-in through `MAKEASOUND_BUILD_CLAP`; MIT, so no licence gate, and CI turns it on). Each one is a static target that exists only where its dependency target exists. A format whose target is missing is skipped silently.
- **UI:** `MakeASoundPluginUI` (eacp-ui: `GenericEditor`, `ResizeGrip`). There is no web-editor layer: a plugin that wants a web page as its editor builds one with eacp's `WebView` itself.
- **Hosting:** `MakeASoundHosting` (`Hosting/`, beside `Plugin/` since `Plugin/Host` is the plugin's view of a host): third-party plugin scanning through a `FormatManager` (VST3; AU on macOS; CLAP with `MAKEASOUND_BUILD_CLAP`), out of process, into a `PluginCache`, plus `Apps/PluginScanner`; and loading VST3 plugins, Audio Units and CLAP plugins as `HostedPlugin`s (a `Plugin`, never in a `PluginWrapper`). Their editors are `MakeASoundHostedEditor`'s, handed to a load as `HostInfo::editors`, so the hosting library itself never links graphics (a CLAP plugin's `clap_host_gui` calls reach its `HostedCLAPEditor` through the `CLAPGuiListener` it registers on the `CLAPHostedPlugin`; `HostedEditorsCLAP-On/-Off.cpp` decides whether CLAP editors are built). `Apps/PluginHost` is the example host (`PluginHost.h` is the headless part the tests drive; on Linux it defaults to X11 windows for the editors). See `Docs/Hosting.md` and `Docs/PluginScanning.md`.
- **Validator:** `MakeASoundValidator` (alias `MakeASound::Validator`, `Validator/`, over the hosting library; `MAKEASOUND_BUILD_VALIDATOR`): its tests, each at a strictness level and each run as one job (one test, one plugin, one seed) in process by `Runner`, reporting an event stream a worker can serialise, plus JSON and JUnit reports (`Report.h`). The test names key users' `--disabled-tests` lists: never rename one. It is the base of `Stressor`, the native validator.
- **Tools:** `Stressor` (`Tools/Stressor`, with `MakeASoundValidator`: its tests in worker processes over `Hosting/Workers/WorkerPool`, a test or a plugin per worker, auval as a job, and Steinberg's VST 3 validator as one only when asked for (`--external vst3validator`; linked into Stressor by `VST3Validator.cmake`, from the SDK's `public.sdk` fetched at the vendored tag, only with `MAKEASOUND_BUILD_VST3_VALIDATOR`, on by default because the released Stressor has it, and run only in a worker, `--makeasound-vst3validator`, never in the main process) (AAX bundles are not validated); CI runs it over the example plugins on every desktop lane; strictness 10 by default (`defaultStrictness`; `Validator::Options`' default stays 5); one binary that is the CLI and its own validation, scan and vst3 validator worker, on macOS an app bundle with `LSUIElement` (`Stressor.app`); its name, identifier, company and version (`MakeASound_VERSION`) are set once in its CMakeLists, stamped in by `eacp_embed_app_info` and written to `<build>/Tools/Stressor/StressorRelease.json`, which EDeploy reads (a contract: add keys, never rename one); exporting operator new/delete through `makeasound_enable_hosting(... EXPORT_ALLOCATORS)` so the allocation test sees a plugin's `new`; its editor tests' windows come from `StressorEditors`, the only part of the tool linking `MakeASoundHostedEditor` and eacp graphics, injected as `Validator/Editors.h`'s `EditorSupport` so the validator library stays graphics-free) and `AUv3Probe` (iOS simulator).

Public umbrellas: `<MakeASound/MakeASoundCore.h>`, `<MakeASound/MakeASound.h>` (the core plus devices) and `<MakeASound/Plugin/MakeASoundPlugin.h>`. The include root is `Lib/`.

## Build

CPM fetches every dependency at configure time. Linux also needs `libasound2-dev`, plus the eacp graphics and libcurl dev packages; see the apt step in `.github/workflows/ci.yml`. A core-only build still fetches eacp: with `-DEACP_BUILD_GRAPHICS=OFF` it needs only libcurl (the `core` job).

```bash
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
./build/Tools/Stressor/Stressor build/VST3   # also build/CLAP, or AU type:subtype:manufacturer
./build/Tools/Stressor/Stressor.app/Contents/MacOS/Stressor build/VST3   # on macOS
```

Each plug-in build copies its bundle into the user's plug-in folder (`MAKEASOUND_INSTALL_PLUGINS` defaults ON); pass `-DMAKEASOUND_INSTALL_PLUGINS=OFF` to leave installed plug-ins alone.

On Windows ARM64, build from a VS dev shell (see memory).

Android: `-DCMAKE_SYSTEM_NAME=Android` (arm64-v8a, API 33; `CMake/AndroidToolchain.cmake` finds the NDK), standalone format only, Null MIDI; APKs come from Gradle in `<build>/AndroidStudio` (see `README.md`).

Web: `emcmake cmake -S . -B build-wasm -G Ninja`. Like Android, `MAKEASOUND_STANDALONE_ONLY` (set in the top-level `CMakeLists.txt`) leaves the standalone the only format and fetches no plug-in SDK; Null MIDI, single-threaded (eacp's web target), miniaudio's default ScriptProcessor backend, `-fwasm-exceptions` and (`EACP_WEB_ATOMICS`, declared early in the top-level `CMakeLists.txt`) `-matomics -mbulk-memory` for every object. An eacp `THREADS` executable (`EACP_WEB_THREADS`) also links the AudioWorklet backend (`Backend::AudioWorklet`, `MakeASoundWebAudioWorklet`'s objects over `CustomBackend-Web.cpp`'s weak "none", in `Lib/Devices.cmake`), tried first at run time, with the ScriptProcessor as its fallback; its page needs COOP/COEP. On the web the recovery thread never starts: Web Audio is reached only from the page's thread. Audio-thread code must read time through `Common/Clock.h`: `steady_clock` throws in a worklet. The test suites run under node (`_makeasound_web_suite`); those linking eacp's nested pump need JSPI (`EACP_WEB_TEST_NODE`). `MakeASoundTests` is disabled in ctest there, since node has no audio device.

- Options: `MAKEASOUND_BUILD_DEVICES`, `_MIDI_BACKEND` (`Auto`, or `Null` for no MIDI), `_BUILD_ALL` (apps, examples, tools, tests, and the defaults of `_BUILD_PLUGIN` and `_BUILD_HOSTING`; ON only as the top-level project, so a workspace adding this tree as a subdirectory sets it), `_BUILD_PLUGIN`, `_BUILD_HOSTING` (needs `_BUILD_PLUGIN`; macOS, Windows and Linux; Linux hosted editors need an X11 window: the `EACP_WINDOW_SYSTEM=x11` environment variable at run time, not a CMake option), `_BUILD_VALIDATOR` (its own flag, apart from `_BUILD_ALL` and the tests: ON only as the top-level project; skipped where `MakeASoundHosting` is not built), `_BUILD_APPS`, `_BUILD_EXAMPLES`, `_BUILD_AAX`, `_BUILD_CLAP`, `_BUILD_OGG_VORBIS` (MSampler's Ogg Vorbis loader over fetched stb_vorbis; default OFF), `_UNITY_BUILD`, `_UNITY_BUILD_TESTS` (forced on with the rest by `_CI_BUILD`; a unity batch is one TU, so each test source keeps its `using`s and helpers inside a namespace named after the file), `_CI_BUILD`, `_INSTALL_PLUGINS`, `_IOS_TEAM`.
- `CMAKE_CXX_SCAN_FOR_MODULES` is OFF on purpose. A scanned source falls out of its unity chunk, which silently un-unities MSVC and clang-cl builds.
- `-DCPM_<Name>_SOURCE=/path` points a dependency at a local checkout.
- As the top-level project, `CMake/Findeacp.cmake` defaults `EACP_BUILD_WEBVIEW` OFF (nothing here has a web UI, so no Node); `-DEACP_BUILD_WEBVIEW=ON` brings it back. As a dependency, eacp's options are the consumer's.
- Plugins are declared with `makeasound_add_plugin(<Name> FORMATS ... SOURCES ...)` (`CMake/MakeASoundPlugin.cmake`). Read that file before changing packaging, bundle layout or signing.
- Examples live in `Plugins/Gain`, `Plugins/GainApp` and `Plugins/Synth`, and demo apps in `Apps/`.

## Conventions

- C++20, namespace `MakeASound` (backends and formats in sub-namespaces). Anything that links `ausdk` is the one exception: it is C++23.
- Always use `auto` for variables. Use RAII. Everything that does not allocate is `noexcept`. Sizes and indices are `int`.
- Platform-specific code goes in per-platform TUs (`Name-macOS.cpp`, `-iOS.mm`, `-Windows.cpp`, `-Linux.cpp`, `-Default.cpp`) selected in CMake. Never use `#if` in a shared TU or header.
- `.clang-format`: Allman, 4 spaces, 85 columns. **Never reorder includes**, since the order is intentional.
- To add a library file, create `Lib/MakeASound/<Folder>/<Name>.{h,cpp}` and list it in that target's `CMakeLists.txt` (`Lib/CMakeLists.txt` for the core, `Lib/Devices.cmake` for `MakeASound`). A core file must not include a `Devices/` header or anything that does. Sources are listed individually. Siblings are included as `"Name.h"`, other folders as `"../Folder/Name.h"`.
- IDE folders are set with `CMAKE_FOLDER`. `CMake/ExternalFolders.cmake` files every dependency target under `External/`.
- **Git:** never commit or push without explicit confirmation in the conversation. Feature branches come off `develop` and their PRs go into `develop`. Only `develop` goes into `main`.

## Commit authorship

- Claude must never be the author, committer or co-author of a commit. Commits are attributed only to the human developer.
- Never add a `Co-Authored-By: Claude` trailer, or any other Claude or Anthropic attribution (such as a "Generated with Claude Code" line), to a commit message.

## Invariants: don't break these

**Device library**
- Neither the audio path nor the MIDI path throws. Errors come back as `Error`, and backends map native codes through `getError`. Recovery runs on its own thread, where an exception has nowhere to go.
- Every notification takes two paths: `notificationCallback` (immediate) and the queue drained by `drainNotifications()`. Keep both fed from `notifyHost`.
- `DeviceManager::openStream` wraps the user callback to set `AudioCallbackInfo::dirty`, because the raw backend never sets it.
- `lastCallbackUs` stays in microseconds.
- Device and MIDI port ids are registry slots keyed by stable identity, not enumeration positions.
- miniaudio is initialised with `ma_ios_session_category_none` and `noAudioSessionActivate`. The iOS session is ours, and preserving this matters when editing `initContext`.
- A stream backend calls `holdSession()` once its stream is open and `releaseSession()` when it closes, never `deactivateSession()`. The last release deactivates, so one `DeviceManager` closing (Speech's microphone, say) does not stop another.
- Defaults are direction-explicit (`getDefaultOutputConfig()`, `...InputConfig()`, `...DuplexConfig()`), because an unwanted capture side costs a microphone permission. `getDefaultConfig()` is only a legacy alias for the duplex one, kept for old callers: don't use it in new code, examples or docs.
- Core MIDI clients live on the process-wide `NotifyLoop` thread. ALSA sends use `snd_seq_event_output` and drain, never `_direct`, which allocates. In WinMM, `drainMessages()` is the audio thread's, so nothing that notifies runs there.

**Plugin core**
- No public `MakeASoundPlugin` header includes a format SDK. eacp is always linked, through the core, but as a style rule its public headers still include eacp only where they need it (`FilePath` through `Common/FilePath.h` is fine). Its `.cpp` files may use eacp Core utilities (today `Realtime/MessageThread*.cpp`, and `Parameters/Parameter.cpp` for `Strings::format`), and `Editor.h` only forward-declares the view.
- Adapters drive `PluginWrapper` in its documented order and never call the plugin's `process` themselves. The wrapper is destroyed on the message thread.
- Audio-thread code is allocation-free. A new realtime path gets a case in the allocation suites: `AllocationTests.cpp` (device library only; it must build without the plugin core), `PluginAllocationTests.cpp`, or the per-format `*AllocationTests`.
- Parameter state keys and host ids derive from the id *path*. Pin `id`/`hostId` before regrouping, or every session and automation lane breaks. A `/` inside one id is doubled in the path (`Parameters/IdPath.h`); build and split paths only through `appendIdSegment` and `splitIdPath`, never by hand.
- Identity is an `IdScheme` profile resolved into an `IdentityPolicy` (`Core/IdentityPolicy.h`). Adapters and `ParameterList` read only the policy's rules, never the profile: a new behaviour is a new rule, not another `isJuceScheme()` check. Index profiles (`JUCELegacyIndex`, `TamberPlug`) count every leaf, hidden ones included; a parameter with a hint past `indexedThroughVersion` is post-port and must move no index.
- `Tests/Identity/*.txt` are golden manifests of every id a host stores for each test plugin. A diff there is a change to a shipped identity: make it on purpose, regenerate with `MAKEASOUND_UPDATE_IDENTITY=1 ./build/Tests/MakeASoundTests --test Identity/<case>`, and review it. `identityProblems()` must stay empty for every test plugin (CI builds RelWithDebInfo, still NDEBUG, where nothing asserts).
- Shipped identities never change: the VST3 class id derivation, AU codes, the AAX ids and the stem-pair order (`stemPairs()` is append-only).
- `ScopedMemoryAllocations` / `AllocationsChecker` is test-only, except `MakeASoundValidator` (and the tools built on it), which links it deliberately, `INTERFACE`, so its interposers compile into the executable and never into the archive. It must still never reach the other libraries or the apps.

**Formats**
- Every VST3 TU includes `VST3Common.h` first, because of the `setState`/`getState` rename in `vstsinglecomponenteffect.h`.
- Objective-C classes are named per module (`MAKEASOUND_AU_VIEW_CLASS`, `MAKEASOUND_AUV3_CLASS`), because the ObjC runtime is shared by the whole process.
- AU and AAX bundles are laid out by hand, not as CMake `BUNDLE` targets, because CMake rewrites the plist on every configure.
- The AU `CFBundleVersion` comes from `ModuleDescription::version`, because macOS keys its component cache on it.
- Don't release the host message thread from an `__attribute__((destructor))`: auval aborts at exit.
- AUv3 on iOS configures the tree a second time for macOS (`MakeASoundDescribeBuild`) to write plists, so plugin sources must also build for macOS.
- Tests reach the AU v2 adapter only through the AudioUnit C API. Components are registered with `AudioComponentRegister`, never found through `AudioComponentFindNext`. The one approved exception is the hosting suites: scanning an Audio Unit *is* a registry lookup, so they scan Apple's always-present `aufx:dely:appl` and `aumu:dls :appl`, and a hosting test that loads an AU fixture registers it and takes the registered `AudioComponent` directly.
- AAX: the SDK is GPLv3/Avid-licensed and fetched only under the flag. The AAX Validator, DigiShell and Avid tools are under NDA. Run them only from a path the user names; never fetch, commit or run them in CI. Only one `dsh` may run at a time, since it uses a fixed port.
- AAX on Windows is x64 only: the SDK does not compile for Windows ARM64, so the format is skipped there. Build an x64 tree to test it.
- `ThirdParty/VST3_SDK` is vendored and trimmed (see `ThirdParty/README.md`).

**Hosting**
- The plugin database's schema (`PluginDescription`, `ModuleScan`, `PluginCacheDocument`) is Tamber Plug's and is append-only: never rename or repurpose a field. `Tests/HostingFixtures.h` pins a file Plug wrote, byte for byte.
- `MakeASoundHosting` has no worker protocol: a `WorkerCommand` carries the argv prefix and the `decode` that reads a worker's stdout, and a consumer assembles its own scanner from `FormatManager::scanTarget` and `prepareWorkerProcess`. The example apps' protocol lives in `Apps/ScanProtocol` (`MakeASoundScanProtocol`): `--makeasound-scan <target>` in, one `MAKEASOUND_SCAN:` line out (`scanResultPrefix`), the `ScanWorkerExit` codes. Nothing in `Lib/` may depend on it. Stdout outside worker mode stays empty.
- No process-wide format registries: what a host scans and stamps is what its `FormatManager` holds. An Audio Unit stamps as its component version, so a cache holding them stamps through the formats (`useFormatStamps`).
- Hosting tests load only `Tests/HostFixtures` and Apple's built-in AUs. A fixture that crashes or hangs is scanned only through a worker.

## Tests

NanoTest, one executable (`MakeASoundTests`), plus `MakeASoundCoreTests`, which links only the core. Suites are gated on which targets exist (see `Tests/CMakeLists.txt`). Allocation suites run only on Apple and Linux, because they need `dlsym(RTLD_NEXT)`. Shared fixtures:

- `Tests/TestPlugins.h`
- `Tests/JuceFixtures.h` (bytes written by JUCE 8.0.12)
- `Tests/TamberPlugFixtures.h` (ClassInfo written by Tamber Plug's AU, what Plug's AU and VST3 published, the ports)
- `Tests/JucePort.h` (with what JUCE 8.0.12's own builds of its twin published)
- `Tests/IdentityManifest.h` (`describeIdentity`, against `Tests/Identity/`)
- `Tests/*TestHost.h`, one per format
- `Tests/HostingFixtures.h` (a plugin database written by Tamber Plug's scanner), `Tests/HostingTestFormats.h` (stub formats), `Tests/FakeScanWorker.cpp` (a worker that misbehaves on request), `Tests/FakeValidateWorker.cpp` (the same for `Scheduler`'s validation workers, `Tests/SchedulerTests.cpp`) and `Tests/HostFixtures/` (VST3 fixture plugins, never installed, built into `<build>/HostFixtures`; `HostFixturePrograms`, also as AU and CLAP, has three programs; the `HostFixtureBroken*` ones fail one validator test each, and `BrokenExitCrash` passes them all and crashes the process at exit, which Stressor reports as a warning). Hosting tests use these and Apple's built-in AUs only, never a third-party plugin.

The per-format allocation suites' format-generic half lives in `Tests/*AllocationDriver.h` (VST3, AU, AUv3, AAX, Standalone, Hosting): the fixture suites call it, and so does `makeasound_add_allocation_tests(<plugin> [TEST_PREFIX <p>])` (`CMake/MakeASoundAllocationTests.cmake`, defined with `MakeASoundPlugin`, so a CPM consumer has it too), which builds `<plugin>-MakeASoundAllocationTests` from `Tests/PluginAllocations/` over every class of that plugin's `describeModule()`; `Tests/PluginAllocations/CMakeLists.txt` runs it over Gain and SynthPlugin. The AU, AUv3 and AAX test hosts get the plugin from the adapter, never from `TestPlugins::Module::lastCreated`.

`PluginTests.cpp` defines the tests' `describeModule()`. Cases that write files use their own temp folder, because ctest runs cases in parallel processes.
