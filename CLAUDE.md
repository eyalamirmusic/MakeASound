# CLAUDE.md

Guidance for Claude Code in this repository. It is deliberately short: it lists what you need every session and the traps the code doesn't make obvious. For detail, read the code and `README.md`. The reference is the code itself, plus `Docs/` and the module READMEs. The index at the end says which `Docs/` file to read when.

## Layout

MakeASound is a C++20 library for platform-agnostic audio, MIDI and audio plugins. Each library is described in full in `Docs/Architecture.md`.

- `MakeASoundCore` (`Audio/`, `Common/`, `Realtime/`, the MIDI vocabulary): no device backend, links only Miro, eacp-core and (privately) ESIMD.
- `MakeASound` (`Devices/`, `MIDI/`, `UI/`): `DeviceManager`, `MidiManager`, `Engine`, over the core.
- `MakeASoundFiles` (`Files/`), `MakeASoundDSP` (`DSP/`), `MSampler` (`MSampler/`): on the core, device-free.
- `MakeASoundGPU` (`GPU/`): the FFT and a spectrum analyzer in compute shaders, over `MakeASoundDSP` and eacp-gpu; skipped without eacp-gpu.
- `MakeASoundSpeech` (`Speech/`): speech to text, over the device library.
- `MakeASoundPlugin` (`Plugin/`): the SDK-free plugin core; formats on top (Standalone, VST3, AU v2, AUv3, AAX, CLAP); `MakeASoundPluginUI`.
- `MakeASoundHosting` (`Hosting/`), `MakeASoundValidator` (`Validator/`), tools `Stressor` and `AUv3Probe` (`Tools/`).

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

- `CMAKE_CXX_SCAN_FOR_MODULES` is OFF on purpose. A scanned source falls out of its unity chunk, which silently un-unities MSVC and clang-cl builds.
- `-DCPM_<Name>_SOURCE=/path` points a dependency at a local checkout.
- Plugins are declared with `makeasound_add_plugin(<Name> FORMATS ... SOURCES ...)` (`CMake/MakeASoundPlugin.cmake`). Read that file before changing packaging, bundle layout or signing.

## Conventions

- C++20, namespace `MakeASound` (backends and formats in sub-namespaces). Anything that links `ausdk` is the one exception: it is C++23.
- Always use `auto` for variables. Use RAII. Everything that does not allocate is `noexcept`. Sizes and indices are `int`.
- Platform-specific code goes in per-platform TUs (`Name-macOS.cpp`, `-iOS.mm`, `-Windows.cpp`, `-Linux.cpp`, `-Default.cpp`) selected in CMake. Never use `#if` in a shared TU or header.
- Comments are the exception: name things instead. Read `Docs/Comments.md` before writing or editing comments.
- `.clang-format`: Allman, 4 spaces, 85 columns. **Never reorder includes**, since the order is intentional.
- To add a library file, create `Lib/MakeASound/<Folder>/<Name>.{h,cpp}` and list it in that target's `CMakeLists.txt` (`Lib/CMakeLists.txt` for the core, `Lib/Devices.cmake` for `MakeASound`). A core file must not include a `Devices/` header or anything that does. Sources are listed individually. Siblings are included as `"Name.h"`, other folders as `"../Folder/Name.h"`.
- IDE folders are set with `CMAKE_FOLDER`. `CMake/ExternalFolders.cmake` files every dependency target under `External/`.
- **Git:** never commit or push without explicit confirmation in the conversation. Feature branches come off `develop` and their PRs go into `develop`. Only `develop` goes into `main`.

## Commit authorship

- Claude must never be the author, committer or co-author of a commit. Commits are attributed only to the human developer.
- Never add a `Co-Authored-By: Claude` trailer, or any other Claude or Anthropic attribution (such as a "Generated with Claude Code" line), to a commit message.

## Hard rules

Always on. The area-specific invariants are in `Docs/Invariants.md`: read its section before changing that area.

- Neither the audio path nor the MIDI path throws. Errors come back as `Error`, and backends map native codes through `getError`. Recovery runs on its own thread, where an exception has nowhere to go.
- Audio-thread code is allocation-free. A new realtime path gets a case in the allocation suites: `AllocationTests.cpp` (device library only; it must build without the plugin core), `PluginAllocationTests.cpp`, or the per-format `*AllocationTests`.
- Parameter state keys and host ids derive from the id *path*. Pin `id`/`hostId` before regrouping, or every session and automation lane breaks. A `/` inside one id is doubled in the path (`Parameters/IdPath.h`); build and split paths only through `appendIdSegment` and `splitIdPath`, never by hand.
- Shipped identities never change: the VST3 class id derivation, AU codes, the AAX ids and the stem-pair order (`stemPairs()` is append-only).
- Every VST3 TU includes `VST3Common.h` first, because of the `setState`/`getState` rename in `vstsinglecomponenteffect.h`.
- AAX: the SDK is GPLv3/Avid-licensed and fetched only under the flag. The AAX Validator, DigiShell and Avid tools are under NDA. Run them only from a path the user names; never fetch, commit or run them in CI. Only one `dsh` may run at a time, since it uses a fixed port.
- The plugin database's schema (`PluginDescription`, `ModuleScan`, `PluginCacheDocument`) is Tamber Plug's and is append-only: never rename or repurpose a field. `Tests/HostingFixtures.h` pins a file Plug wrote, byte for byte.

## Tests

NanoTest, one executable (`MakeASoundTests`), plus `MakeASoundCoreTests`, which links only the core. Cases that write files use their own temp folder, because ctest runs cases in parallel processes. Fixtures and the allocation drivers: `Docs/Tests.md`.

## Index

- Library internals, MSampler, Speech, formats, hosting, validator, Stressor → `Docs/Architecture.md`
- Android or Web builds, the full `MAKEASOUND_*` option list, eacp WebView default, example locations → `Docs/Build.md`
- Device library, plugin core, format adapters or hosting changes → `Docs/Invariants.md` (the section for that area)
- Writing or changing tests, fixtures, identity manifests, allocation suites → `Docs/Tests.md`
- Plugin hosting and loading → `Docs/Hosting.md`
- Plugin scanning and the cache → `Docs/PluginScanning.md`
- Writing or editing comments, or moving them into docs → `Docs/Comments.md`
