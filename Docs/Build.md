# Build details

Platform builds and every CMake option, moved verbatim from `CLAUDE.md` (which keeps the everyday commands).

## Android

Android: `-DCMAKE_SYSTEM_NAME=Android` (arm64-v8a, API 33; `CMake/AndroidToolchain.cmake` finds the NDK), standalone format only, Null MIDI; APKs come from Gradle in `<build>/AndroidStudio` (see `README.md`).

## Web

Web: `emcmake cmake -S . -B build-wasm -G Ninja`. Like Android, `MAKEASOUND_STANDALONE_ONLY` (set in the top-level `CMakeLists.txt`) leaves the standalone the only format and fetches no plug-in SDK; Null MIDI, single-threaded (eacp's web target), miniaudio's default ScriptProcessor backend, `-fwasm-exceptions` and (`EACP_WEB_ATOMICS`, declared early in the top-level `CMakeLists.txt`) `-matomics -mbulk-memory` for every object. An eacp `THREADS` executable (`EACP_WEB_THREADS`) also links the AudioWorklet backend (`Backend::AudioWorklet`, `MakeASoundWebAudioWorklet`'s objects over `CustomBackend-Web.cpp`'s weak "none", in `Lib/Devices.cmake`), tried first at run time, with the ScriptProcessor as its fallback; its page needs COOP/COEP. On the web the recovery thread never starts: Web Audio is reached only from the page's thread. Audio-thread code must read time through `Common/Clock.h`: `steady_clock` throws in a worklet. The test suites run under node (`_makeasound_web_suite`); those linking eacp's nested pump need JSPI (`EACP_WEB_TEST_NODE`). `MakeASoundTests` is disabled in ctest there, since node has no audio device.

## Options

- Options: `MAKEASOUND_BUILD_DEVICES`, `_MIDI_BACKEND` (`Auto`, or `Null` for no MIDI), `_BUILD_ALL` (apps, examples, tools, tests, and the defaults of `_BUILD_PLUGIN` and `_BUILD_HOSTING`; ON only as the top-level project, so a workspace adding this tree as a subdirectory sets it), `_BUILD_PLUGIN`, `_BUILD_HOSTING` (needs `_BUILD_PLUGIN`; macOS, Windows and Linux; Linux hosted editors need an X11 window: the `EACP_WINDOW_SYSTEM=x11` environment variable at run time, not a CMake option), `_BUILD_VALIDATOR` (its own flag, apart from `_BUILD_ALL` and the tests: ON only as the top-level project; skipped where `MakeASoundHosting` is not built), `_BUILD_APPS`, `_BUILD_EXAMPLES`, `_BUILD_AAX`, `_BUILD_CLAP`, `_BUILD_OGG_VORBIS` (MSampler's Ogg Vorbis loader over fetched stb_vorbis; default OFF), `_BUILD_FLAC` (the FLAC reader and writer and MSampler's FLAC loader over fetched libFLAC 1.5.0, or a local checkout with `-DCPM_FLAC_SOURCE=<path>`; default OFF), `_UNITY_BUILD`, `_UNITY_BUILD_TESTS` (forced on with the rest by `_CI_BUILD`; a unity batch is one TU, so each test source keeps its `using`s and helpers inside a namespace named after the file), `_CI_BUILD`, `_INSTALL_PLUGINS`, `_IOS_TEAM`.
- As the top-level project, `CMake/Findeacp.cmake` defaults `EACP_BUILD_WEBVIEW` OFF (nothing here has a web UI, so no Node); `-DEACP_BUILD_WEBVIEW=ON` brings it back. As a dependency, eacp's options are the consumer's.
- `MakeASoundFFTKernel` and `MakeASoundSincKernel`, linked by `MakeASoundDSP`, hold the kernels of the `FFT` and the `SincResampler`. Each compiles its kernel through ESIMD's `esimd_target_kernel_sources`: once for the build's own instruction set and, when built for x86-64 alone, once more for AVX2, chosen at run time. With `CMAKE_OSX_ARCHITECTURES="arm64;x86_64"` there is one compile, so the x86-64 slice runs the SSE2 one. Both targets are optimized in every configuration, Debug included (`esimd_force_optimization`).
- Examples live in `Plugins/Gain`, `Plugins/GainApp` and `Plugins/Synth`, and demo apps in `Apps/`.
