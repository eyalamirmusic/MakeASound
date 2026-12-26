# Invariants: don't break these

Area-specific invariants, moved verbatim from `CLAUDE.md`. The cross-cutting ones (no throwing on the audio or MIDI path, allocation-free audio thread, id paths, shipped identities, AAX tools, `VST3Common.h` first, the plugin database schema) stay in `CLAUDE.md` under "Hard rules". Read the section for the area you are changing.

## Audio core

- `SampleBuffer<T>` (`float` or `double`; `Buffer` is `SampleBuffer<float>`) is move-only, because a copy would have to alias or allocate, and neither is right on an audio thread. Its only allocating members are the two owning constructors, `setSize` and `copyOf`. `setSize` never releases capacity, so after one call at the largest shape every equal-or-smaller call is allocation-free.
- `SampleBuffer`'s bulk operations live in `Buffer.cpp` and go through ESIMD's array functions (`applyGain` and `addFrom` on floats) or `memset` and `memmove` (`clear`, `copyFrom`, `clearChannels`), which are optimized in Debug builds too. A loop in their place would be fast only where the compiler optimizes it. No public header includes ESIMD. `addFrom` never fuses its multiply and add on floats, so every platform gets the same bits.
- `ProcessContext::prepare` reserves the MIDI buffers (stand-ins included), `paramChanges` and the bus vectors; none of them grows after it.
- `Processor::prepare` never runs on the audio thread or concurrently with `process`. `Engine` meets a re-opened device in a shape nobody prepared for with silence and a restart request instead.
- `ProcessSpec::sampleRate` stays a double, exactly as the host gave it; a rounded rate never feeds time-to-sample maths.
- A `Playhead` field the host did not supply keeps its default (120 BPM, 4/4), so a processor reads every field without a zero tempo or a 0/0 meter. Adapters treat a host tempo or time signature of 0 as not supplied.

## Device library

- Every notification takes two paths: `notificationCallback` (immediate) and the queue drained by `drainNotifications()`. Keep both fed from `notifyHost`.
- `DeviceManager::openStream` wraps the user callback to set `AudioCallbackInfo::dirty`, because the raw backend never sets it.
- `lastCallbackUs` stays in microseconds.
- Device and MIDI port ids are registry slots keyed by stable identity, not enumeration positions.
- miniaudio is initialised with `ma_ios_session_category_none` and `noAudioSessionActivate`. The iOS session is ours, and preserving this matters when editing `initContext`.
- A stream backend calls `holdSession()` once its stream is open and `releaseSession()` when it closes, never `deactivateSession()`. The last release deactivates, so one `DeviceManager` closing (Speech's microphone, say) does not stop another.
- Defaults are direction-explicit (`getDefaultOutputConfig()`, `...InputConfig()`, `...DuplexConfig()`), because an unwanted capture side costs a microphone permission. `getDefaultConfig()` is only a legacy alias for the duplex one, kept for old callers: don't use it in new code, examples or docs.
- Core MIDI clients live on the process-wide `NotifyLoop` thread. ALSA sends use `snd_seq_event_output` and drain, never `_direct`, which allocates. In WinMM, `drainMessages()` is the audio thread's, so nothing that notifies runs there.
- `notifyHost` can run on the audio thread (PulseAudio raises Started from the callback's worker), so it does not allocate: `pendingNotifications` is reserved once in the constructor and `takeNotifications` copies it rather than moving it, keeping that capacity; `notificationCallback` is a `shared_ptr` so delivery copies it without allocating.
- The miniaudio callback's scratch buffers are sized at open and never grown. A period larger than the open's `maxBlockSize` gets a silent block whose `maxBlockSize` is the period, which `Engine` silences and restarts for. The route latency is read once per open, never from the callback (on macOS it is a HAL round-trip).
- Recovery re-opens on its own worker, never from the notification callback: on macOS that callback runs inside a Core Audio property listener, and tearing the device down there deadlocks on the listener's lock. `shouldRun` is cleared before any teardown (`stop`, `setBackend`), so a recovery already under way finds the stream disowned, and the worker is joined before the device and context it re-opens are destroyed. On AAudio `noAutoStartAfterReroute` stays on, so a reroute goes through recovery too.
- A thread of ours that calls `getDevices()` on Windows holds a COM apartment meanwhile (`ScopedDeviceEnumeration` in the settings panel's `DeviceScanner`): miniaudio's WASAPI enumeration enters none, and without one it can fail and return an empty list. `getDevices()` holds the device lock, which the message thread's opens need too, so `DeviceScanner` rests after each scan in proportion to its length.
- `Engine` never calls the processor's `prepare()` on the audio thread. A block the spec does not fit is silenced, its MIDI dropped, and a restart requested for the host thread. Fit is checked on every block, because a stream re-opened in the old shape raises no `dirty`.
- `StreamConfig::voiceProcessing` is not reflected, so files that serialize a `StreamConfig` (the standalone's settings) stay byte for byte what earlier builds wrote.
- ALSA's input thread takes no lock and does not allocate. The host parks it (a `WakeFd` write and a handshake) to change the open-port list; notifications reach `notifyHost` through the sweeper thread; the input buffer is sized once at open. Sends build SysEx fragments on the stack, pointing at the caller's bytes.
- ALSA port names stay `<client name>:<port name> <client>:<port>`: hosts already store them.
- Web AudioWorklet: `process()` raises `busy` before reading `closing`, and an uninit raises `closing` before waiting for `busy` to fall (a Dekker pair), so no block touches the device after the wait. A stream is freed only once its context has closed (`makeasound_worklet_closed`). The context is closed, not suspended by `emscripten_destroy_audio_context`, which would leave the worklet's thread behind.
- MIDI inputs: `drainMessages()` only try-locks the input list and skips the block when it is contended, so the audio thread never waits. A port is built and opened (which allocates) before it joins the list, and its native side is torn down in its destructor, under the lock and before its storage goes. `MidiInputPipe::open` sizes everything the MIDI thread touches, so `feed()` and `drainInto()` stay allocation-free.
- The MIDI thread never notifies: it raises `MidiInputFlags`, and the backend publishes them from a thread that may lock. `notifyHost` calls the host's callback with no lock held, and a backend updates its own state before raising, so the callback may call back into the manager.
- MIDI port names (Core MIDI's display-name fallback, WinMM's `szPname` plus port number) are strings hosts already store: don't change how they are composed.
- WinMM: the input callback calls no multimedia function but `midiInAddBuffer`, and never re-arms a buffer once the port is closing; re-arming one that `midiInReset` handed back wedges the machine minutes later. Outgoing SysEx goes through `sysExOut`, sized at open; a longer dump is refused, never allocated for.
- Core MIDI sends build their packet lists on the stack (`PacketListBuffer`, not zeroed), never on the heap.

## Plugin core

- No public `MakeASoundPlugin` header includes a format SDK. eacp is always linked, through the core, but as a style rule its public headers still include eacp only where they need it (`FilePath` through `Common/FilePath.h` is fine). Its `.cpp` files may use eacp Core utilities (today `Realtime/MessageThread*.cpp`, and `Parameters/Parameter.cpp` for `Strings::format`), and `Editor.h` only forward-declares the view.
- Adapters drive `PluginWrapper` in its documented order and never call the plugin's `process` themselves. The wrapper is destroyed on the message thread.
- Identity is an `IdScheme` profile resolved into an `IdentityPolicy` (`Core/IdentityPolicy.h`). Adapters and `ParameterList` read only the policy's rules, never the profile: a new behaviour is a new rule, not another `isJuceScheme()` check. Index profiles (`JUCELegacyIndex`, `TamberPlug`) count every leaf, hidden ones included; a parameter with a hint past `indexedThroughVersion` is post-port and must move no index.
- `Tests/Identity/*.txt` are golden manifests of every id a host stores for each test plugin. A diff there is a change to a shipped identity: make it on purpose, regenerate with `MAKEASOUND_UPDATE_IDENTITY=1 ./build/Tests/MakeASoundTests --test Identity/<case>`, and review it. `identityProblems()` must stay empty for every test plugin (CI builds RelWithDebInfo, still NDEBUG, where nothing asserts).
- `ScopedMemoryAllocations` / `AllocationsChecker` is test-only, except `MakeASoundValidator` (and the tools built on it), which links it deliberately, `INTERFACE`, so its interposers compile into the executable and never into the archive. It must still never reach the other libraries or the apps.

## Formats

- Objective-C classes are named per module (`MAKEASOUND_AU_VIEW_CLASS`, `MAKEASOUND_AUV3_CLASS`), because the ObjC runtime is shared by the whole process.
- AU and AAX bundles are laid out by hand, not as CMake `BUNDLE` targets, because CMake rewrites the plist on every configure.
- The AU `CFBundleVersion` comes from `ModuleDescription::version`, because macOS keys its component cache on it.
- Don't release the host message thread from an `__attribute__((destructor))`: auval aborts at exit.
- AUv3 on iOS configures the tree a second time for macOS (`MakeASoundDescribeBuild`) to write plists, so plugin sources must also build for macOS.
- Tests reach the AU v2 adapter only through the AudioUnit C API. Components are registered with `AudioComponentRegister`, never found through `AudioComponentFindNext`. The one approved exception is the hosting suites: scanning an Audio Unit *is* a registry lookup, so they scan Apple's always-present `aufx:dely:appl` and `aumu:dls :appl`, and a hosting test that loads an AU fixture registers it and takes the registered `AudioComponent` directly.
- AAX on Windows is x64 only: the SDK does not compile for Windows ARM64, so the format is skipped there. Build an x64 tree to test it.
- `ThirdParty/VST3_SDK` is vendored and trimmed (see `ThirdParty/README.md`).
- A tail change (`Plugin::notifyHostTailChanged()`, message thread) reaches each host only as its SDK allows:
  - AU v2 posts `kAudioUnitProperty_TailTime`; AUv3 sends KVO for `tailTime`.
  - CLAP's `host_tail->changed()` is audio-thread only, so `tailChanged()` raises a flag and only `process()` takes it, never `flush()` or `on_main_thread()`. While active it also calls `request_process()`, for a sleeping plugin; while inactive it does not, since that would ask the host to activate it.
  - VST3 and AAX have no such announcement and do nothing. Never stand in `kLatencyChanged` or another restart flag: hosts restart the plugin for it.

## AAX

- Each mono or stereo output bus past the main one is an aux output stem, up to Pro Tools' 256 output channels per instance. The host appends the accepted stems' channels to `context.outputs` after the main stem's, in described order, so the first stem the host refuses ends the list and the recorded offsets stay contiguous. `AddAuxOutputStem` is unchecked: a host with no aux outputs returns an error there.
- `layoutFor` fixes the bus flags before `acceptsLayout`: the stem buses active by default, every other bus past the main one inactive. They stay so even when the host later refuses a stem, since the plugin approved that layout; a refused stem's bus renders into the wrapper's scratch.
- `describeEffects()` replaces the record of accepted stems, keyed by effect id, the stem formats the controller reports and the class the description created. An instance only binds stems recorded for its own class, and only those whose bus its layout still has at the same width, so it never indexes host outputs past what describe recorded. The rest are cleared every block, and every other aux bus renders into scratch.
- `createWrapper` counts the aux channels before anything can fail, so an unready instance still clears them. `bindOutput` zeroes each bound stem, so its channels are written even when the plugin or its bypass leaves the bus alone. The aux render path allocates nothing: every table is sized in `createWrapper`.

## MSampler

- The audio thread never drops the last reference to a sample. Every `Sample` comes from `makeSample()` through `makeMessageThreadPtr()`, whose reaper holds a reference until `use_count()` is 1. A pointer still in a voice, a queued command or the game's hands reads 2 or more; once it reads 1, no other thread can copy it, so the reaper's release on the message thread is safe.
- `SPSCQueue::pop()` moves the command out, so a queue slot holds no sample reference once the audio thread has taken it. `Mixer::applyCommands` resets each command's `SamplePtr`, and `moveToTail` moves a voice rather than copying it, so neither touches a last reference.
- `makeMessageThreadPtr()` and its reaper are the core's (`Realtime/MessageThreadPtr.h`); `MSampler::` only re-exports the names, so a process has one reaper.
- The reaper destroys what it releases outside its mutex, since a destructor may track or release another pointer. It calls `callAfter` outside the mutex too, since a dropped pass ends inside the scheduler and takes the mutex.
- Each reaper pass is a one-shot `callAfter`, scheduled only while something is tracked, so nothing repeats to keep a web runtime alive past `main()`. A pass that runs schedules the next; one that the scheduler drops unrun only clears the pending flag. The reaper is an immortal singleton, so it outlives every pointer it tracks.
- `releaseHostMessageThread()` drains the reaper before it detaches: afterwards no pass runs, and what is still tracked would leak with the unloaded module.

## Convolution

- `IRPlayer` has one worker thread, one mutex for its state and every push into its `ConvolverPublisher` (`EA::GUIToRealTime` takes one writer at a time), and a second mutex that only serialises `prepare()` calls. The audio thread takes neither: `process()` only calls `pull()` and runs the `CrossfadingConvolver`.
- Every change of source or settings bumps `generation` under the mutex. The worker resamples and constructs without the mutex, and compares its generation under it before it publishes, so a build for an old rate or an old response is dropped. A request is a flag, not a queue: at most one build runs and one waits.
- `prepare()` builds without the mutex too, with `preparing` set, so loads meanwhile only store and request their source, which the worker builds once the flag clears. It replaces every slot of the publisher, with silence before it builds and with the result after, which is safe only because `process()` never runs during `prepare()`.
- A build may throw `std::bad_alloc`. `UnlockedBuildScope` takes the mutex back and clears the build's flag either way; `prepare()` lets the exception through and stays silent, and the worker drops the build and keeps the convolver in use.
- `ConvolverPublisher` pulls once when constructed and after `replaceAll()`: until a first pull `EA::Fifo` has no read position, and its writer would not see that the slots are full.
- A full FIFO drops the value pushed, so the publisher keeps the newest convolver and the worker retries every 20 ms until it goes in. The audio thread pulls nothing during a crossfade, so this also happens while audio runs.
- `IRPlayerOptions::onResponseChanged` only ever runs from the message loop, through a `ChangeNotifier` that posts with a `weak_ptr` to the callback, so it never runs under the mutex and the destructor never waits for it. The tail keeps its old value until `prepare()` has built, or failed: a call that runs meanwhile must not read a passing 0.
- `ConvolutionReverb` announces its tail when the length in seconds differs from the last one announced. A new sample rate alone announces nothing: it needs a new activation, after which a host asks again.
- Convolvers come from `makeMessageThreadPtr()`, so the audio thread may drop the outgoing one when a fade ends.
- During a crossfade the outgoing convolver renders first, into scratch, since the incoming one may overwrite an input that the output aliases.

## Hosting

- `MakeASoundHosting` has no worker protocol: a `WorkerCommand` carries the argv prefix and the `decode` that reads a worker's stdout, and a consumer assembles its own scanner from `FormatManager::scanTarget` and `prepareWorkerProcess`. The example apps' protocol lives in `Apps/ScanProtocol` (`MakeASoundScanProtocol`): `--makeasound-scan <target>` in, one `MAKEASOUND_SCAN:` line out (`scanResultPrefix`), the `ScanWorkerExit` codes. Nothing in `Lib/` may depend on it. Stdout outside worker mode stays empty.
- No process-wide format registries: what a host scans and stamps is what its `FormatManager` holds. An Audio Unit stamps as its component version, so a cache holding them stamps through the formats (`useFormatStamps`).
- Hosting tests load only `Tests/HostFixtures` and Apple's built-in AUs. A fixture that crashes or hangs is scanned only through a worker.

## Speech

- Nothing asks the user for anything, or opens the microphone, unless the Info.plist has the usage description it needs: the system ends an app that does. `requestAuthorization` never asks while headless, so the tests never prompt.
- The microphone is a `DeviceManager` input stream. Speech never uses an `AVAudioEngine` or touches `AVAudioSession` directly.
- `Recognizer::endSession` destroys the session outside `sessionLock`, so its teardown (which may stop a stream) never waits on a thread inside `appendAudio`.
- `Recognizer::finish` re-checks `Shared::owner` after `onError`, which may destroy the `Recognizer`.

## The FFT's vector kernel

- `DSP/FFTKernel/FFTKernelBody.cpp` is the kernel, written against `esimd::F32::lanes` so that one source serves every vector width. It gathers `ComplexFFTKernelBody.h` (the half-size complex transform), `RealFFTKernelBody.h` (the pass between that and the real signal's bins) and `SpectrumKernelBody.h` (`multiplyAdd`, `getMagnitudes`), which share `FFTVector.h`. It ends in the `exportKernel` that ESIMD's `KernelTiers.h` asks for.
- `MakeASoundFFTKernel`, the kernel and the choice between its compiles, is a target in a folder of its own because `esimd_force_optimization` optimizes it in every configuration, and under MSVC that changes the flags of the whole folder. `ComplexFFT`, `FFT` and `Spectrum` stay in `MakeASoundDSP`, at the build's own settings.
- `MakeASoundDSP` links the kernel targets `PUBLIC`, because they carry the `ESIMD_HAS_AVX2_KERNELS` that every file calling `esimd::runnableKernels` has to agree on. The linker keeps one copy of that template for the whole program, and one compiled without the definition never runs the AVX2 kernel.
- `esimd_force_optimization` also turns multiply-add contraction off, so only what asks for `esimd::F32::fma` or `fnma` is fused: the single values left over after the last whole vector are not.
- `esimd_target_kernel_sources` alone adds `FFTKernelBody.cpp` to the target, never the source list too. It compiles the file once at the build's own settings and, when built for x86-64 alone, once more for AVX2. Compile definitions the kernel needs go on the target, because properties of the file do not reach the AVX2 compile.
- `FFTKernel.cpp` chooses per operation: the widest of `esimd::runnableKernels` whose `minSize` for that operation fits, or else the baseline one. The widest is the one with the largest `minSize`, not the last in the range: built entirely with `/arch:AVX512`, clang-cl makes a baseline wider than the AVX2 kernel. A tie goes to the later kernel, which has FMA. An `FFT` and a `Convolver` choose when constructed, `multiplyAdd` and `getMagnitudes` on every call. `Convolver` calls its kernel without comparing bin counts: its history, its sums and the response's partitions all come from the response's FFT size. The first choice in a process copies the runnable kernels into a function-local static, because fetching them on every call is measurable on small spectra. That neither allocates nor throws, so an audio thread may be the first to choose.
- Everything in these files except `exportKernel` sits in an unnamed namespace, and it calls no other inline function or function template except those of `ESIMD/Vector.h` and `std::array` of its vectors, whose names differ per width: not even `std::min`, `std::swap` or `std::sqrt(float)`. The linker keeps one copy of any other such function for the whole program, and if that copy came from the AVX2 compile, it would crash a CPU without those instructions. To check a change, build for x86-64 alone in Debug and compare the symbols that `nm` lists as defined in the kernel's two object files, `FFTKernelBody.cpp` and the one under `esimd_kernels`: they may share only compiler runtime helpers.
- `FFTKernel` is all that crosses between the kernel and `ComplexFFT`, `FFT`, `Spectrum` and `Convolver`: function pointers, raw pointers and plain numbers, never a vector. The complex transform's table has a layout that depends on the lane count, so the kernel that fills it is the only one that may read it. The real pass's twiddles are plain bins that any kernel can read.
- The complex transform's vector passes leave, in lane `n` of their vectors, the transform of every `lanes`-th value from `n`. `combineFFTLaneTransforms` expects that layout and makes the whole transform of it.
- `combineMirroredBins` takes bins `x` and `y` that mirror each other and the twiddle `t` at `x`: with `s = (x + conj(y)) * scale` and `d = (x - conj(y)) * t`, `x` becomes `s + d` and `y` becomes `conj(s - d)`. The twiddles run from bin 0 to `lastBin / 2` and hold the direction and the scaling: at bin `k`, `-i * 0.5 * exp(-2 * pi * i * k / size)` forward and `i * exp(2 * pi * i * k / size) / size` in the inverse, where `size` is the real signal's. It treats bin 0 like any other, so `FFT` sets the edge bins itself, and `packed` has one bin more than the complex transform.
- `transformFFTBlock` is declared `inline` because GCC otherwise leaves it as a call in the innermost loop.
- The names in these files start with or contain `FFT`, `Vector` or `Lanes`, because a unity build puts them in the same file as other sources' unnamed namespaces.

## The resampler's vector kernel

- `DSP/SincKernel/SincKernelBody.cpp` filters one whole channel per call, edges included, and `SincResampler::resample` runs the widest kernel. The rules above on `esimd_target_kernel_sources`, unnamed namespaces and the functions a kernel may call hold here too, and the names contain `Sinc`.
- `MakeASoundSincKernel` is a target in a folder of its own for the same reason as `MakeASoundFFTKernel`. With contraction off there too, the kernel asks for every fused multiply-add through `esimd::F32::fma`, single values included.
- The table is made of plain rows that any kernel can read, because `sincTapsMultiple` is a multiple of every kernel's `sincTapsPerStep`. Loads are unaligned, and only a window wholly inside the source is read a vector at a time.
- `getInterpolatedSincPosition` gives both the output length and the kernel's positions, so that the two agree.

## The Visualizer's shaders

- WARP, Direct3D's software adapter, crashes on ARM64 when one compiled kernel needs more than about 8 KB of stack: past that its JIT addresses 32-bit stack slots from the zero register instead of `sp`. Functions are inlined at every call, so each unrolled use of `LiquidRaymarcher`'s field costs about 2 KB. That is why Liquid is marched, shaded and composed by three kernels, the largest near 7.5 KB. After adding to one, run the `Visualizer/` tests on Windows ARM64 with `EACP_D3D12_WARP=1`.
- The field's balls stay unrolled: as a loop inside the marching loops they make a frame about ten times slower on WARP.

## Files

- The readers' `read`/`readInt32` never allocate: each reader allocates its scratch once, at `open()` (`makeReadScratch`), and `FileSource` turns stdio buffering off, because stdio would otherwise allocate its buffer on the first read. The writers allocate their scratch at `open()` too (`makeWriteScratch`).
- The writers' destructors call `finish()` inside a catch-all, because building the final header can throw `std::bad_alloc` and a consumer's sink may throw, and nothing may leave a destructor.
- `FileAccess-Default.cpp` needs a 64-bit `off_t`: CMake defines `_FILE_OFFSET_BITS=64` for the library, so 32-bit Linux gets one too. Windows opens through `_wfsopen` with `_SH_DENYNO`, for paths outside the ANSI code page and the same sharing `fopen` gives elsewhere (`_wfopen_s` would deny it).
- A WAV header written with `headerPadding` puts the first chunk after the format chunk at byte 96 whether the header is RIFF (with `JUNK`) or RF64 (with `ds64`), so `finish()` can turn it into RF64 in place. Keep the `JUNK` and `ds64` sizes in step.
- AIFF `'sowt'` is written for `pcm16` only, because Core Audio reads every `'sowt'` file as 16-bit.
- libFLAC's decoder allocates lazily: Rice partition arrays per channel, output buffers for a larger block, and silence buffers when it decodes past a missing frame. `FlacReader` keeps reads allocation-free in two ways. `open()` primes the decoder with two synthetic silent frames (`FlacPriming`) that use the largest block and the highest partition order on every channel. The decoder is also flushed and repositioned before each frame, so it never fills a gap with silence (about 2% on sequential decoding). The Files tests hook `operator new`, not `malloc`, so they cannot see a regression here: recheck at the `malloc` level after a libFLAC version bump. One gap is known: libFLAC does not check frame headers against STREAMINFO, so a hostile or mis-synced frame can still make it reallocate.
- `FlacReader` never trusts STREAMINFO's length beyond what the source can hold, because callers size buffers from `numFrames()`. The bound is one largest block per smallest possible frame: a 6-byte header, 1 byte per channel (a subframe is really at least 12 bits) and a 2-byte CRC. It must never exceed a valid frame's size, or real files lose their stated length, and it holds only because blocks larger than STREAMINFO's maximum are dropped. The same bound applies to a length found by decoding, since that comes from sample numbers in frame headers, so every length `open()` reports fits in the file's bytes. The size check uses the decoder's block size, not the frame header's: a seek trims the header's.
- `FlacReader` bounds what a file can make it read with a byte allowance, counted in libFLAC's read callback: 4 times the source plus 16 MiB for the length scan and for decoding forward in a read, and 16 MiB plus 256 of the largest blocks, uncompressed, for seeking (running out there only falls back to decoding forward). An error libFLAC reports also costs its 8 KiB buffer, because it can decode one buffer many times over (it reports none while seeking), and a decoded block that moves forward is refunded. When the allowance runs out the callback aborts, the length scan stops at what it has found, and a read gives up on the block: it reads as 0 without another search, and reading on into another failure doubles the range given up.
- `FlacWriter`'s own code does not allocate in `write`/`writeInt32`, but libFLAC makes a few `malloc` calls in the first few thousand frames after `open()` (its MD5 and bit buffers): 1 for mono and stereo, up to 7 for 8 channels.
- A sink's exception never crosses libFLAC's C frames: `FlacWriter`'s callbacks catch it, and it is rethrown once libFLAC has returned.
- `FlacWriter::framesWritten()` never exceeds what is in the file once the writer has failed: it then reports the frame counts libFLAC passed with the writes the sink took, not the frames handed to libFLAC, which buffers a block. A sink failure mid-stream leaves libFLAC in an error state, in which its finish does not patch STREAMINFO.
- With no frames written, libFLAC's finish stores a minimum frame size of 16777215 and a maximum of 0 in STREAMINFO. `FlacWriter` then writes the header from `open()` over it again, so an empty file is byte for byte what `open()` wrote.
- `FlacWriter`'s bytes are not pinned as the WAV and AIFF ones are: libFLAC chooses predictors with floating-point and SIMD code, so they may differ between platforms and library versions while decoding to the same samples. Its tests compare decoded samples and header fields instead.
