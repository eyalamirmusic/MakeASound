# Third-party code kept in this tree

Everything else MakeASound depends on is fetched by CPM at configure time. What
lives here is vendored instead, so a checkout builds offline and the copy can be
trimmed to what the library uses.

## VST3_SDK

Steinberg's VST 3 SDK, version 3.8.1 (`v3.8.1_build_84`, commit `3cdf9ca`), MIT
licensed. The SDK's own `LICENSE.txt` and `README.md` sit at the top of the
folder and inside each of its sub-repositories (`base`, `pluginterfaces`,
`public.sdk`), and `VST3_Usage_Guidelines.pdf` is the trademark guide the README
refers to: the "VST" name and the VST Compatible logo are optional, and used
only on the terms in there.

`base` and `pluginterfaces` are complete. `public.sdk` is cut down to the plugin
side of a single-component effect: `source/common` (iids, string conversion,
`MemoryStream`, `CPluginView`), `source/main` (the factory, module init and the
three platform entry files), `source/vst` (`AudioEffect`, `EditController`,
`SingleComponentEffect`, buses, parameters, presets, representation and the
headers around them), the header-only `source/vst/utility`, and from
`source/vst/hosting` what a host needs to load a module and talk to it:
`module` with its three platform loaders (`module_mac.mm`, `module_win32.cpp`,
`module_linux.cpp`), `hostclasses`, `pluginterfacesupport`, `parameterchanges`
and `eventlist`. The rest of hosting (`plugprovider`, `connectionproxy`,
`processdata`, `hostdataexchangehandler`, whose wiring `MakeASoundHosting` does
itself), the samples, the wrappers, `vstgui4`, `moduleinfo`, `cmake`, `doc` and
`tutorials` are left out; `vstgui4` is under its own BSD-style licence and
nothing here needs it.

`CMakeLists.txt` in this directory builds it as the static target `vst3sdk`, in
place of the SDK's own CMake. It defines `DEVELOPMENT=1` or `RELEASE=1` per
configuration as the SDK expects, and records the platform's entry file on the
target as `MAKEASOUND_VST3_SDK_MAIN` (and the export list on macOS as
`MAKEASOUND_VST3_SDK_EXPORTS`), because `bundleEntry`, `InitDll` and
`ModuleEntry` must be compiled into the plugin binary itself, where a static
archive would let the linker drop them. The hosting files build separately as the
static target `vst3sdk-hosting`, with the one loader for the platform added in
CMake (`module_mac.mm` as Objective-C++ under ARC), so no plugin links them;
`MakeASoundHosting` and the tests do. One SDK file is edited (see "Local
changes" below). Under MSVC the
target compiles with `/Zc:__cplusplus`, because `module_win32.cpp` chooses its
C++20 path by `SMTG_CPP20`, which reads `__cplusplus`, and MSVC otherwise
reports `199711L` and compiles the pre-C++20 path, which does not build under
C++20. On iOS the target has no loader (hosting is macOS and Windows for now,
and `module_mac.mm` is Cocoa's), only the platform-neutral host side.

To update: clone `steinbergmedia/vst3sdk` at the new tag with the `base`,
`pluginterfaces` and `public.sdk` submodules, replace the folders above with the
same selection of files (`source/vst/hosting/{module,hostclasses,
pluginterfacesupport,parameterchanges,eventlist}.{h,cpp}` and the three
`module_*` loaders included, taken from the same tag: the `public.sdk` submodule
commit it pins, `586dc5e` for 3.8.1), bump this note and rebuild
`MakeASoundTests`, whose `VST3SDKTests.cpp` links the target, whose `VST3/`
suites link `vst3sdk-hosting`, and whose hosting suites load modules through it.
Then apply the local changes below again, unless the new tag has its own fix.
Bump the tag in `Tools/Stressor/VST3Validator.cmake` too: Steinberg's
validator, which Stressor links and runs in a worker as its opt-in "vst3
validator" job when built with `MAKEASOUND_BUILD_VST3_VALIDATOR`, is built there
over these targets from
the rest of `public.sdk` (the validator sample, the test suite and the hosting
files left out here), fetched at the same tag, so the headers both copies hold
must stay one commit's.

### Local changes

- `public.sdk/source/vst/hosting/module_win32.cpp`: `Win32Module::load` and
  `loadAsPackage` build their `filesystem::path` from the UTF-8 module path
  with a new `pathFromUTF8` (`std::u8string` under C++20, `u8path` before),
  and the load error names the path with `toUTF8`. Under C++20 the SDK builds
  the path with the narrow `std::string` constructor, which reads the ANSI code
  page on Windows, so a VST3 whose path has a character outside it was taken
  for a single DLL and failed to load ("Access is denied" from `LoadLibraryW`
  on the bundle folder), and one whose UTF-8 bytes the code page leaves
  undefined could make the constructor throw. A path that is not valid UTF-8
  makes `pathFromUTF8` throw, as `u8path` does, so `load` catches that and
  fails with a reason instead of letting it out of `Module::create`.
  `HostedVST3/aPluginInANonAsciiFolderScansAndLoads`, the `HostingScannerApp`
  non-ASCII cases and `VST3SDK/aPathThatIsNotUtf8FailsToLoadWithAReason`
  (Windows only) cover it. The other narrow path
  constructions in that file (`getModulePaths`' known folders,
  `getModuleInfoPath`, `validateBundleStructure`, `getSnapshots`) are left as
  they are: MakeASound never calls them. Steinberg's `master` (3.8.0 and the
  3.8.1 here) still has the narrow constructor.

## AudioUnitSDK (not in this tree)

Apple's AudioUnitSDK, Apache-2.0, is the one SDK `ThirdParty/CMakeLists.txt`
builds without vendoring: on macOS it is fetched by CPM at the pinned tag
(`AudioUnitSDK-1.4.0`, `DOWNLOAD_ONLY`) and compiled as the static target
`ausdk` from its twelve `src/AudioUnitSDK/*.cpp` files, because the tag is
stable, the license is permissive, and nothing in it is trimmed or edited. Its
headers include `<expected>`, so the target carries C++23 PUBLIC and only the AU
adapter and the `-AU` modules compile under it. To move to a newer release,
change the tag.
