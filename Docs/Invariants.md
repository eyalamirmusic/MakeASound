# Invariants: don't break these

Area-specific invariants, moved verbatim from `CLAUDE.md`. The cross-cutting ones (no throwing on the audio or MIDI path, allocation-free audio thread, id paths, shipped identities, AAX tools, `VST3Common.h` first, the plugin database schema) stay in `CLAUDE.md` under "Hard rules". Read the section for the area you are changing.

## Audio core

- `Buffer` is move-only, because a copy would have to alias or allocate, and neither is right on an audio thread. Its only allocating members are the two owning constructors, `setSize` and `copyOf`. `setSize` never releases capacity, so after one call at the largest shape every equal-or-smaller call is allocation-free.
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
- A lost stream under `DeviceLossPolicy::StopAndReport` is closed on the recovery worker for the same reason. `deviceLost` is the once-only claim: whoever turns it true (a stopped notification, or the watchdog under `deviceMutex`) is the one that notifies. The watchdog is needed besides the notification, because miniaudio posts none when a WASAPI device fails to stop.
- `start()` closes the open stream before it replaces the callback or the config, in `DeviceManager` and in the miniaudio backend alike: a lost stream may still be inside the old callback until its device is uninitialised. Closing waits for the thread delivering the notification, so a start from inside the `DeviceLost` callback is refused (`isInsideLossCallback`) rather than left to deadlock.
- `DeviceWatcher` makes, uses and destroys its source on its own thread, which on Windows holds the COM apartment. OS callbacks only record that something changed, through a weak reference, so one that arrives after the unregistration touches nothing.
- `StreamConfig::voiceProcessing` and `lossPolicy` are not reflected, so files that serialize a `StreamConfig` (the standalone's settings) stay byte for byte what earlier builds wrote.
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

## AAX

- Each mono or stereo output bus past the main one is an aux output stem, up to Pro Tools' 256 output channels per instance. The host appends the accepted stems' channels to `context.outputs` after the main stem's, in described order, so the first stem the host refuses ends the list and the recorded offsets stay contiguous. `AddAuxOutputStem` is unchecked: a host with no aux outputs returns an error there.
- `layoutFor` fixes the bus flags before `acceptsLayout`: the stem buses active by default, every other bus past the main one inactive. They stay so even when the host later refuses a stem, since the plugin approved that layout; a refused stem's bus renders into the wrapper's scratch.
- `describeEffects()` replaces the record of accepted stems, keyed by effect id, the stem formats the controller reports and the class the description created. An instance only binds stems recorded for its own class, and only those whose bus its layout still has at the same width, so it never indexes host outputs past what describe recorded. The rest are cleared every block, and every other aux bus renders into scratch.
- `createWrapper` counts the aux channels before anything can fail, so an unready instance still clears them. `bindOutput` zeroes each bound stem, so its channels are written even when the plugin or its bypass leaves the bus alone. The aux render path allocates nothing: every table is sized in `createWrapper`.

## MSampler

- The audio thread never drops the last reference to a sample. Every `Sample` comes from `makeSample()` through `makeMessageThreadPtr()`, whose reaper holds a reference until `use_count()` is 1. A pointer still in a voice, a queued command or the game's hands reads 2 or more; once it reads 1, no other thread can copy it, so the reaper's release on the message thread is safe.
- `SPSCQueue::pop()` moves the command out, so a queue slot holds no sample reference once the audio thread has taken it. `Mixer::applyCommands` resets each command's `SamplePtr`, and `moveToTail` moves a voice rather than copying it, so neither touches a last reference.
- The reaper destroys what it releases outside its mutex, since a destructor may track or release another pointer. It calls `callAfter` outside the mutex too, since a dropped pass ends inside the scheduler and takes the mutex.
- Each reaper pass is a one-shot `callAfter`, scheduled only while something is tracked, so nothing repeats to keep a web runtime alive past `main()`. A pass that runs schedules the next; one that the scheduler drops unrun only clears the pending flag. The reaper is an immortal singleton, so it outlives every pointer it tracks.

## Hosting

- `MakeASoundHosting` has no worker protocol: a `WorkerCommand` carries the argv prefix and the `decode` that reads a worker's stdout, and a consumer assembles its own scanner from `FormatManager::scanTarget` and `prepareWorkerProcess`. The example apps' protocol lives in `Apps/ScanProtocol` (`MakeASoundScanProtocol`): `--makeasound-scan <target>` in, one `MAKEASOUND_SCAN:` line out (`scanResultPrefix`), the `ScanWorkerExit` codes. Nothing in `Lib/` may depend on it. Stdout outside worker mode stays empty.
- No process-wide format registries: what a host scans and stamps is what its `FormatManager` holds. An Audio Unit stamps as its component version, so a cache holding them stamps through the formats (`useFormatStamps`).
- Hosting tests load only `Tests/HostFixtures` and Apple's built-in AUs. A fixture that crashes or hangs is scanned only through a worker.

## Speech

- Nothing asks the user for anything, or opens the microphone, unless the Info.plist has the usage description it needs: the system ends an app that does. `requestAuthorization` never asks while headless, so the tests never prompt.
- The microphone is a `DeviceManager` input stream. Speech never uses an `AVAudioEngine` or touches `AVAudioSession` directly.
- `Recognizer::endSession` destroys the session outside `sessionLock`, so its teardown (which may stop a stream) never waits on a thread inside `appendAudio`.
- `Recognizer::finish` re-checks `Shared::owner` after `onError`, which may destroy the `Recognizer`.

## Files

- The readers' `read`/`readInt32` never allocate: each reader allocates its scratch once, at `open()` (`makeReadScratch`), and `FileSource` turns stdio buffering off, because stdio would otherwise allocate its buffer on the first read. The writers allocate their scratch at `open()` too (`makeWriteScratch`).
- The writers' destructors call `finish()` inside a catch-all, because building the final header can throw `std::bad_alloc` and a consumer's sink may throw, and nothing may leave a destructor.
- `FileAccess-Default.cpp` needs a 64-bit `off_t`: CMake defines `_FILE_OFFSET_BITS=64` for the library, so 32-bit Linux gets one too. Windows opens through `_wfsopen` with `_SH_DENYNO`, for paths outside the ANSI code page and the same sharing `fopen` gives elsewhere (`_wfopen_s` would deny it).
- A WAV header written with `headerPadding` puts the first chunk after the format chunk at byte 96 whether the header is RIFF (with `JUNK`) or RF64 (with `ds64`), so `finish()` can turn it into RF64 in place. Keep the `JUNK` and `ds64` sizes in step.
- AIFF `'sowt'` is written for `pcm16` only, because Core Audio reads every `'sowt'` file as 16-bit.
