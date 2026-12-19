# Invariants: don't break these

Area-specific invariants, moved verbatim from `CLAUDE.md`. The cross-cutting ones (no throwing on the audio or MIDI path, allocation-free audio thread, id paths, shipped identities, AAX tools, `VST3Common.h` first, the plugin database schema) stay in `CLAUDE.md` under "Hard rules". Read the section for the area you are changing.

## Device library

- Every notification takes two paths: `notificationCallback` (immediate) and the queue drained by `drainNotifications()`. Keep both fed from `notifyHost`.
- `DeviceManager::openStream` wraps the user callback to set `AudioCallbackInfo::dirty`, because the raw backend never sets it.
- `lastCallbackUs` stays in microseconds.
- Device and MIDI port ids are registry slots keyed by stable identity, not enumeration positions.
- miniaudio is initialised with `ma_ios_session_category_none` and `noAudioSessionActivate`. The iOS session is ours, and preserving this matters when editing `initContext`.
- A stream backend calls `holdSession()` once its stream is open and `releaseSession()` when it closes, never `deactivateSession()`. The last release deactivates, so one `DeviceManager` closing (Speech's microphone, say) does not stop another.
- Defaults are direction-explicit (`getDefaultOutputConfig()`, `...InputConfig()`, `...DuplexConfig()`), because an unwanted capture side costs a microphone permission. `getDefaultConfig()` is only a legacy alias for the duplex one, kept for old callers: don't use it in new code, examples or docs.
- Core MIDI clients live on the process-wide `NotifyLoop` thread. ALSA sends use `snd_seq_event_output` and drain, never `_direct`, which allocates. In WinMM, `drainMessages()` is the audio thread's, so nothing that notifies runs there.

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

## Hosting

- `MakeASoundHosting` has no worker protocol: a `WorkerCommand` carries the argv prefix and the `decode` that reads a worker's stdout, and a consumer assembles its own scanner from `FormatManager::scanTarget` and `prepareWorkerProcess`. The example apps' protocol lives in `Apps/ScanProtocol` (`MakeASoundScanProtocol`): `--makeasound-scan <target>` in, one `MAKEASOUND_SCAN:` line out (`scanResultPrefix`), the `ScanWorkerExit` codes. Nothing in `Lib/` may depend on it. Stdout outside worker mode stays empty.
- No process-wide format registries: what a host scans and stamps is what its `FormatManager` holds. An Audio Unit stamps as its component version, so a cache holding them stamps through the formats (`useFormatStamps`).
- Hosting tests load only `Tests/HostFixtures` and Apple's built-in AUs. A fixture that crashes or hangs is scanned only through a worker.

## Files

- The readers' `read`/`readInt32` never allocate: each reader allocates its scratch once, at `open()` (`makeReadScratch`), and `FileSource` turns stdio buffering off, because stdio would otherwise allocate its buffer on the first read. The writers allocate their scratch at `open()` too (`makeWriteScratch`).
- The writers' destructors call `finish()` inside a catch-all, because building the final header can throw `std::bad_alloc` and a consumer's sink may throw, and nothing may leave a destructor.
- `FileAccess-Default.cpp` needs a 64-bit `off_t`: CMake defines `_FILE_OFFSET_BITS=64` for the library, so 32-bit Linux gets one too. Windows opens through `_wfsopen` with `_SH_DENYNO`, for paths outside the ANSI code page and the same sharing `fopen` gives elsewhere (`_wfopen_s` would deny it).
- A WAV header written with `headerPadding` puts the first chunk after the format chunk at byte 96 whether the header is RIFF (with `JUNK`) or RF64 (with `ds64`), so `finish()` can turn it into RF64 in place. Keep the `JUNK` and `ds64` sizes in step.
- AIFF `'sowt'` is written for `pcm16` only, because Core Audio reads every `'sowt'` file as 16-bit.
