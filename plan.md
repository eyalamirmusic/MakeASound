# Plan: migrate from std::filesystem to eacp::FilePath

Branches: each phase is a feature branch cut from `develop` with its pull request
into `develop`; `main` takes `develop` alone.

## Goal

Move MakeASound from `std::filesystem` to `eacp::FilePath` and `eacp::Files`. Import
the type into the library's namespace so code writes just `FilePath`:

```cpp
namespace MakeASound
{
using eacp::FilePath;
}
```

`std::filesystem` stays only where eacp has no equivalent and doesn't need one (see
"What stays on std::filesystem").

## Decisions taken

1. **MakeASoundCore links eacp-core PUBLIC.** We no longer keep a core-only build free
   of eacp for clients. eacp is always fetched; the `DEVICES OR MSAMPLER OR PLUGIN`
   condition around `find_package(eacp)` goes away. Files, MSampler and Plugin get
   eacp through the core, and the "eacp stays out of public headers" rules for them
   are dropped.
2. **Client-facing types stay `std::string`.** Plug, tamber-web and Modalics (Toolbox,
   BeatScholar) were checked on 2026-12-07. Changing any of the following breaks
   them, so they keep their current type:
   - `PluginDescription::path` and `ModuleScan::path`. These also hold AU triples
     (`aufx:dely:appl`) and `Internal:...` ids, and are Miro JSON in the plugin cache
     and the scan-worker protocol, pinned byte for byte by `Tests/HostingFixtures.h`.
   - `PluginCacheDocument::searchPaths`.
   - Return types: `PluginCache::path()`, `defaultPluginCachePath()`,
     `currentExecutablePath()`, `Standalone::settingsPath()`.
   - Fields: `ScanSessionOptions::searchFolders`, `ScanSessionOptions::cachePath`,
     `ScanSessionSummary::cachePath`.
   - The `HostFormat` virtuals (`defaultSearchFolders`, `findTargets`, `scan`), which
     Modalics' Toolbox overrides.

   **Parameters** may become `const FilePath&`: every client passes `std::string` or a
   literal, and `FilePath` converts from both implicitly.
3. **eacp gained what we were missing first.** eacp PR #363 (merged as `48f9d3a9`)
   added `Files::absolute`, `Files::canonical`, `Files::weaklyCanonical` and
   `FilePath / FilePath`.

## eacp::FilePath in brief

- One UTF-8 `std::string` with `/` separators on every platform. `FilePath.h`
  includes only `<string>` and `<string_view>`; `eacp/Core/Utils/StdPath.h`'s
  `toStdPath()` is the way back to `std::filesystem::path`.
- Built implicitly from `const char*`, `std::string`, `std::string_view` and
  `std::filesystem::path` (wide text on Windows becomes UTF-8, `\` becomes `/`).
  `FilePath::fromNative` and `fromWide` take native text.
- Out: `str()`, `c_str()`, `nativeString()` (backslashes on Windows), `wide()`.
- Text-only members: `parentDirectory()`, `fileName()`, `stem()`, `extension()`,
  `withExtension()`, `hasExtension()`, `sibling()`, `lexicallyNormal()`,
  `relativeTo()`, `isAbsolute()`, `operator/`.
- Disk operations are free functions in `eacp::Files` and return a bool or an empty
  path on failure; they don't throw. Examples: `exists`, `isFile`, `isDirectory`,
  `createDirectories`, `removeAll`, `removeFile`, `copyFile`, `copyDirectory`,
  `moveFile`, `isSameFile`, `readFile`, `writeFileAtomically`, `forEachEntry`,
  `listDirectory`, `absolute`, `canonical`. Note that `writeFile` and
  `writeFileAtomically` do throw on failure. File size and modification time live on
  `eacp::File`.

### Differences that bite

- **`operator/` joins text.** It inserts one `/` and appends: an absolute right-hand
  side is **not** substituted, so `"a" / "/b"` is `"a//b"`, where
  `std::filesystem::path` gives `"/b"`. Check every converted join whose right side
  could be absolute.
- **`==` compares the text byte for byte.** `"a/b"` and `"a//b"` differ. There is no
  `<`, no `std::hash` and no `operator<<`. Nothing in MakeASound keys a container on a
  path today: keys are `Hosting::pathKey` text, and that stays.
- **`Files::copyDirectory` deletes the destination first**, unlike a recursive
  `std::filesystem::copy`.
- **`Files::forEachEntry` visits entries in name order**, unlike
  `directory_iterator`.
- **`absolute()` keeps `.` and `..` on POSIX** but removes them on Windows. Call
  `lexicallyNormal()` afterwards when one form matters.

## What stays on std::filesystem

These convert at the boundary with `eacp::toStdPath()`:

- **Scan stamps** (`Hosting/Scan/StampClock*.cpp`, `fs::last_write_time`,
  `fs::file_size`). The stamps are Unix seconds on macOS and Linux and seconds since
  1601 on Windows, and they are in every cache already written. `File::modificationTime()`
  uses an unspecified epoch, so switching would invalidate every cache.
- **VST3's `ScopedWorkingDirectory`** (`VST3/VST3Format.cpp`). It sets the working
  directory, which eacp can't do.
- **Test-only operations:** `resize_file`, setting `last_write_time`,
  `create_directory_symlink`, `fs::path::preferred_separator`.

## Inventory (develop at 36ea160)

| Target | Lib/Tool lines | Public signatures that change | Test lines |
|---|---|---|---|
| Core, devices, DSP, MSampler, Plugin core, Validator, the VST3/CLAP/AAX/AUv3 adapters, Apps, Plugins | 0 | – | 24 (Validator, Standalone) |
| MakeASoundFiles | 9 | `FileSource(path)`, `FileSink(path)` | 18 |
| AU (AUDescribe) | 5 | `writeAudioComponentsPlist`, `writeAppExtensionPlist` | 9 |
| Hosting | 50 in 12 files, most in `Scan/Scanner.cpp` | none public; internal `PathText.h`, `SearchFolders.h`, `StampClock.h` | 193 |
| Stressor | 12 in 4 files | none | 24 |
| Shared test helpers (`Tests/TestFiles.h`) | – | – | 2 |

None of the clients calls the four public signatures that change.

## Phases

Every phase builds and runs the full test suite on `win`, `linux` and `studio`, never
on the MacBook. The Windows run matters most, because separators and wide strings are
where behaviour changes.

### Phase 1: groundwork, Files and the AU plist

- CMake:
  - `MakeASoundCore` links `eacp-core` PUBLIC.
  - Always `find_package(eacp)`.
  - Drop the now-redundant eacp link lines in Files, MSampler and Plugin.
  - Keep the core-only "no audio/MIDI backend" link check in `Tests/CMakeLists.txt`,
    minus anything about eacp.
- Add `Lib/MakeASound/Common/FilePath.h` with `using eacp::FilePath;` in
  `namespace MakeASound`, and include it from the core umbrella.
- Files:
  - `FileSource(const FilePath&)` and `FileSink(const FilePath&)`.
  - `Detail::openFile(const FilePath&, bool)`: `_wfsopen(path.wide().c_str(), ...)` on
    Windows and `std::fopen(path.c_str(), ...)` elsewhere.
  - Callers passing literals or strings keep compiling.
- AU:
  - `writeAudioComponentsPlist` and `writeAppExtensionPlist` take `const FilePath&`.
  - Open the output through `toStdPath` (or `Files::writeFileAtomically`).
  - `EntryPoint.cpp` and `DescribeMain.cpp` pass `const char*` and keep compiling.
- Tests: FilesStreamTests, FilesHardeningTests, FilesWavReaderTests and AUPlistTests
  use `FilePath`, except `resize_file`, which stays on `std::filesystem`.
- CLAUDE.md:
  - The core bullet: links Miro and eacp-core.
  - The MSampler bullet: eacp no longer PRIVATE or out of its headers.
  - The `MAKEASOUND_BUILD_MSAMPLER` "skip the eacp fetch" note.
  - The plugin-core invariant "No public MakeASoundPlugin header includes eacp": relax
    it or keep it as a style rule, whichever the user prefers.

### Phase 2: Hosting internals

- `Scan/Scanner.cpp`:
  - `directory_iterator` becomes `Files::forEachEntry`.
  - `is_directory`, `is_regular_file` and `exists` become `Files::`.
  - `fs::canonical` becomes `Files::canonical`.
  - The `/ "Contents"` joins become `FilePath`.
  - The stamp helpers keep `std::filesystem` through `toStdPath`.
- `Scan/SearchFolders.{h,cpp}`:
  - `addIfPresent(Vector<std::string>&, const FilePath&)`.
  - `expanded()` returns `FilePath`.
  - `has_filename` / `has_relative_path` become `fileName().empty()` and friends.
  - The VST3/CLAP `*Folders-*.cpp` callers pass literals and keep compiling.
- `FormatManager.cpp` (`targetExists`), `PluginCache.cpp` (`create_directories`,
  `remove`) and `Scan/ExecutablePath.cpp` (`fs::absolute` becomes `Files::absolute`)
  move to `Files::`.
- `PathText.h`:
  - `pathText(const FilePath&)`.
  - Remove `stdPath()` once nothing calls it.
  - `pathKey` is unchanged.
- No public Hosting type changes (decision 2). `Tests/HostingFixtures.h` and the
  identity manifests must stay byte-identical: they are the check that nothing moved.

### Phase 3: Stressor

- `Discovery.cpp`, `Session.cpp`, `GuiModel.cpp` and `UI/MainWindow.cpp` move to
  `FilePath`: `fileName()`, `withExtension()`, `/`, and `Files::isDirectory`.
- This also fixes a latent Windows bug: these files read non-ASCII paths back through
  `std::filesystem::path::string()`.

### Phase 4: tests

- `Tests/TestFiles.h`: `freshFolder()` returns `FilePath`.
- The fixture-path builders (`std::filesystem::path(MAKEASOUND_HOST_FIXTURE_*_DIR) /
  ...`, about 20 files across Hosting and Validator) become `FilePath(...) / ...`.
- Hosting, Stressor and Standalone helpers move to `Files::`:
  - `HostFixtureCopies.h`. Mind `copyDirectory` deleting its destination first.
  - `StressorToolHelpers.h`, `SchedulerTests.cpp`, `StandaloneTests.cpp`, and others.
- Test-only gaps stay on `std::filesystem` through `toStdPath`:
  - `HostingStampTests-Linux.cpp` (sets the mtime)
  - `HostingCacheTests.cpp` (`create_directory_symlink`)
  - `FilesHardeningTests.cpp` (`resize_file`)
  - `HostingCLAPScanTests.cpp` (`preferred_separator`)
- Remove the stale `#include <filesystem>` in `HostingWorkerPoolTests.cpp`.

## Done when

- `grep -rn "std::filesystem\|<filesystem>" Lib Tools Apps Plugins` lists only the
  "What stays" sites.
- Tests use `std::filesystem` only for the test-only gaps.
- CI is green on every lane, and the identity manifests and `HostingFixtures.h` are
  unchanged.
- Plug, tamber-web and Modalics still build against the new `develop`. Their
  maintainers should need no source change, given decision 2.
