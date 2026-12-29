cmake_minimum_required(VERSION 3.31)

if (CMAKE_SYSTEM_NAME STREQUAL "Android" AND NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/CMake/AndroidToolchain.cmake")
endif ()

project(MakeASound VERSION 0.1.0)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")

# Before anything is fetched, so the dependencies configure under it too.
include(MakeASoundDefaults)

if (PROJECT_IS_TOP_LEVEL)
    makeasound_default_setup()
endif ()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)

# A source CMake scans for modules falls out of its target's unity build, which
# silently un-unities MSVC and clang-cl builds. Nothing here uses modules.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(MAKEASOUND_UNITY_BUILD "Enable unity (jumbo) build for the MakeASound library" OFF)
option(MAKEASOUND_UNITY_BUILD_TESTS "Compile the test executables as unity builds" OFF)
option(MAKEASOUND_CI_BUILD
       "Mirror the flag set CI builds with: unity builds here and in every dependency, eacp's own CI set" OFF)

# Cache entries, because the dependencies read them when CPM configures them.
if (MAKEASOUND_CI_BUILD)
    set(MAKEASOUND_UNITY_BUILD ON CACHE BOOL
            "Enable unity (jumbo) build for the MakeASound library" FORCE)
    set(MAKEASOUND_UNITY_BUILD_TESTS ON CACHE BOOL
            "Compile the test executables as unity builds" FORCE)
    set(EACP_CI_BUILD ON CACHE BOOL "Mirror the exact flag set used by CI builds" FORCE)
    set(MIRO_UNITY_BUILD ON CACHE BOOL "Enable CMake unity build for the Miro library" FORCE)
    set(ESIMD_UNITY_BUILD ON CACHE BOOL "Compile ESIMD as a CMake unity build" FORCE)
endif ()

# Off for a consumer that wants only MakeASoundCore: no miniaudio fetch, no
# platform audio or MIDI framework, and no apps, standalone format or main tests.
option(MAKEASOUND_BUILD_DEVICES
       "Build MakeASound, the device library (audio and MIDI I/O; fetches miniaudio)" ON)
option(MAKEASOUND_BUILD_MSAMPLER
       "Build MSampler, sample playback for games" ON)
# Needs the device library. Links Apple's Speech framework into what uses it.
option(MAKEASOUND_BUILD_SPEECH
       "Build MakeASoundSpeech, speech to text (SFSpeechRecognizer on Apple)" ON)
# Off, nothing is fetched for it, Files::OggVorbisReader is not built and
# MSampler's loadOggVorbis() loads nothing.
option(MAKEASOUND_BUILD_OGG_VORBIS
       "Fetch stb_vorbis (public domain) and build Ogg Vorbis reading in MakeASoundFiles and MSampler" OFF)
# Off, nothing is fetched for it, MSampler's loadFlac() loads nothing and the
# ConvolutionReverb example is skipped.
option(MAKEASOUND_BUILD_FLAC
       "Fetch libFLAC (BSD) and build the FLAC reader and writer in MakeASoundFiles and FLAC loading in MSampler"
       ${PROJECT_IS_TOP_LEVEL})
# Auto is Core MIDI, WinMM or the ALSA sequencer, and the null backend where the
# platform has none (Android, Emscripten).
set(MAKEASOUND_MIDI_BACKEND "Auto" CACHE STRING
    "The device library's MIDI backend: Auto (the platform's own, or Null where there is none) or Null")
set_property(CACHE MAKEASOUND_MIDI_BACKEND PROPERTY STRINGS Auto Null)
# A workspace that adds this tree as a subdirectory cannot make
# PROJECT_IS_TOP_LEVEL true, so it sets this instead.
option(MAKEASOUND_BUILD_ALL
       "Build the apps, examples, tools and tests too (default: only as the top-level project)"
       ${PROJECT_IS_TOP_LEVEL})
option(MAKEASOUND_BUILD_APPS "Build the example/demo apps (with MAKEASOUND_BUILD_ALL only)" ON)
option(MAKEASOUND_BUILD_TESTS "Build the unit tests (with MAKEASOUND_BUILD_ALL only)" ON)
option(MAKEASOUND_BUILD_PLUGIN "Build MakeASoundPlugin, the SDK-free plugin core"
       ${MAKEASOUND_BUILD_ALL})
option(MAKEASOUND_BUILD_HOSTING
       "Build MakeASoundHosting, scanning and loading third-party plugins (needs MAKEASOUND_BUILD_PLUGIN)"
       ${MAKEASOUND_BUILD_ALL})
# Apart from MAKEASOUND_BUILD_ALL, so a consumer building a validation tool turns
# it on alone.
option(MAKEASOUND_BUILD_VALIDATOR
       "Build MakeASoundValidator, the plugin validator library (needs MAKEASOUND_BUILD_HOSTING)"
       ${PROJECT_IS_TOP_LEVEL})
option(MAKEASOUND_BUILD_STRESSOR
       "Build the Stressor validator tool without the rest of Tools/ (needs MAKEASOUND_BUILD_VALIDATOR)"
       OFF)
# ON, as Stressor ships, so CI and every local build test the tool that is
# released; it matters only where Stressor is built.
option(MAKEASOUND_BUILD_VST3_VALIDATOR
       "Fetch Steinberg's VST 3 validator and link it into Stressor, for its opt-in \"vst3 validator\" job"
       ON)
option(MAKEASOUND_BUILD_CONVOLUTION_BENCH
       "Build ConvolutionBench, which checks and times the DSP library's convolvers (with the rest of Tools/ only)"
       OFF)
option(MAKEASOUND_BUILD_SAMPLER_BENCH
       "Build SamplerBench, which times an MSampler voice (with the rest of Tools/ only)"
       OFF)
option(MAKEASOUND_BUILD_EXAMPLES
       "Build the example plugins in Plugins/ (with MAKEASOUND_BUILD_ALL only)" ON)
option(MAKEASOUND_INSTALL_PLUGINS "Copy each built plug-in bundle into the user's plug-in folder" ON)
option(MAKEASOUND_BUILD_AAX
       "Fetch Avid's AAX SDK and build the AAX format (macOS, Windows x64; needs MAKEASOUND_BUILD_PLUGIN)" OFF)
option(MAKEASOUND_ENABLE_ASIO
       "Fetch Steinberg's ASIO SDK headers (Windows; needs MAKEASOUND_BUILD_DEVICES)" OFF)
option(MAKEASOUND_BUILD_CLAP
       "Fetch the CLAP headers (MIT) and build the CLAP format (desktop; needs MAKEASOUND_BUILD_PLUGIN)" OFF)

# PACE signing of AAX bundles; see AAX_WCGUID in CMake/MakeASoundPlugin.cmake. No
# password is passed: wraptool reads it from the keychain. The default wraptool
# and signtool are the newest installed.
if (WIN32)
    set(program_files_x86 "$ENV{ProgramFiles\(x86\)}")

    if (NOT program_files_x86)
        set(program_files_x86 "C:/Program Files (x86)")
    endif ()

    file(TO_CMAKE_PATH "${program_files_x86}" program_files_x86)
    set(program_files "$ENV{ProgramFiles}")

    if (NOT program_files)
        set(program_files "C:/Program Files")
    endif ()

    file(TO_CMAKE_PATH "${program_files}" program_files)
    set(pace_wraptool_default
        "${program_files}/PACEAntiPiracy/Eden/Fusion/Versions/6/bin/wraptool.exe")
    set(pace_signtool_default
        "${program_files_x86}/Windows Kits/10/bin/10.0.26100.0/x64/signtool.exe")

    if (NOT MAKEASOUND_PACE_WRAPTOOL)
        file(GLOB pace_wraptools
             "${program_files_x86}/PACEAntiPiracy/Eden/Fusion/Versions/*/wraptool.exe")

        if (pace_wraptools)
            list(SORT pace_wraptools COMPARE NATURAL ORDER DESCENDING)
            list(GET pace_wraptools 0 pace_wraptool_default)
        endif ()
    endif ()

    if (NOT MAKEASOUND_PACE_SIGNTOOL)
        file(GLOB pace_signtools
             "${program_files_x86}/Windows Kits/10/bin/10.*/x64/signtool.exe")

        if (pace_signtools)
            list(SORT pace_signtools COMPARE NATURAL ORDER DESCENDING)
            list(GET pace_signtools 0 pace_signtool_default)
        endif ()
    endif ()

    set(MAKEASOUND_PACE_SIGNTOOL "${pace_signtool_default}" CACHE FILEPATH
        "The signtool wraptool runs (10.0.22621.755 or newer for Artifact Signing)")
    set(MAKEASOUND_PACE_SIGNING_DLIB "" CACHE FILEPATH
        "Artifact Signing's Azure.CodeSigning.Dlib.dll (x64), which signtool loads")
    set(MAKEASOUND_PACE_SIGNING_METADATA "" CACHE FILEPATH
        "Artifact Signing's metadata.json: endpoint, account and certificate profile")
else ()
    set(pace_wraptool_default "/Applications/PACEAntiPiracy/Eden/Fusion/Current/bin/wraptool")
endif ()

set(MAKEASOUND_PACE_WRAPTOOL "${pace_wraptool_default}"
    CACHE FILEPATH "PACE's wraptool, used to sign AAX bundles")
set(MAKEASOUND_PACE_ACCOUNT "" CACHE STRING
    "The iLok account that signs AAX bundles (empty: wraptool's default)")
set(MAKEASOUND_PACE_SIGN_ID "" CACHE STRING
    "The identity wraptool signs AAX bundles with: the Developer ID Application on macOS, the certificate's SHA-1 thumbprint on Windows")
option(MAKEASOUND_PACE_REQUIRED
       "Fail when an AAX bundle with an AAX_WCGUID cannot be PACE signed" OFF)
set(MAKEASOUND_PACE_TIMEOUT 600 CACHE STRING
    "Seconds each wraptool run may take before it is stopped as failed (0: no limit)")

# Set only by an iOS tree on the macOS sub-build that writes the AUv3 plists
# (see _makeasound_add_describe_build in CMake/MakeASoundPlugin.cmake).
option(MAKEASOUND_DESCRIBE_BUILD "Internal: the host build of the AUv3 plist tools" OFF)

# A .vst3 is a shared module on Linux, so every static archive linked into it,
# the dependencies' included, has to be position independent.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
    # The link already names -lobjc, so Xcode's runtime flag would add it twice
    # (ld: "ignoring duplicate libraries"). eacp's tree sets the same.
    set(CMAKE_XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME NO)
endif ()

# Release LTO to match eacp, whose Release archives are LTO bitcode under Clang
# that a link without -flto cannot read (GNU ld: "file format not recognized").
function(set_makeasound_target_settings target)
    if (MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    elseif (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE
                -Wall -Wextra -Wpedantic)
    endif ()

    set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endfunction()

# A library of ours: the settings above, and a unity build under
# MAKEASOUND_UNITY_BUILD.
function(makeasound_library_settings target)
    if (MAKEASOUND_UNITY_BUILD)
        set_target_properties(${target} PROPERTIES UNITY_BUILD ON)
    endif ()

    set_makeasound_target_settings(${target})
endfunction()

# Windows TUs that include windows.h, out of their unity batch, since it defines
# min, max, near and far for every file after it. NO_DEFINES for a TU that sets
# WIN32_LEAN_AND_MEAN itself.
function(makeasound_isolate_windows_sources)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "NO_DEFINES" "" "")
    set_source_files_properties(${ARG_UNPARSED_ARGUMENTS} PROPERTIES
            SKIP_UNITY_BUILD_INCLUSION ON)

    if (NOT ARG_NO_DEFINES)
        set_source_files_properties(${ARG_UNPARSED_ARGUMENTS} PROPERTIES
                COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
    endif ()
endfunction()

# The web (Emscripten) throws wasm's own exceptions, so every object in a link is
# compiled with them, the dependencies' included. eacp sets the same for its own
# subtree only.
if (EMSCRIPTEN)
    add_compile_options(-fwasm-exceptions)
    add_link_options(-fwasm-exceptions)

    # eacp's option, declared here first so that it covers every object of the
    # tree, the dependencies fetched before eacp included: atomics and bulk
    # memory, so one build of the libraries links into both one-thread and
    # THREADS (-pthread) executables, the ones that get the AudioWorklet
    # backend (Lib/Devices.cmake).
    option(EACP_WEB_ATOMICS "Compile the web build with atomics, for THREADS apps" ON)

    if (EACP_WEB_ATOMICS)
        add_compile_options(-matomics -mbulk-memory)
    endif ()
endif ()

# Android and the web load no plug-in module, so the standalone is their only
# format: no VST3, CLAP or AAX, and no SDKs fetched for them.
if (ANDROID OR EMSCRIPTEN)
    set(MAKEASOUND_STANDALONE_ONLY ON)
else ()
    set(MAKEASOUND_STANDALONE_ONLY OFF)
endif ()

# Every dependency of ours, in one place. Miro first, so its revision is the
# one eacp gets. eacp always, since MakeASoundCore links eacp-core.
find_package(Miro REQUIRED)
find_package(eacp REQUIRED)

if (MAKEASOUND_BUILD_DEVICES OR MAKEASOUND_BUILD_MSAMPLER OR MAKEASOUND_BUILD_PLUGIN)
    find_package(ResEmbed REQUIRED)
endif ()

if (MAKEASOUND_BUILD_DEVICES)
    find_package(Miniaudio REQUIRED)

    if (MAKEASOUND_ENABLE_ASIO)
        find_package(ASIOSDK REQUIRED)
    endif ()
endif ()

if (MAKEASOUND_BUILD_OGG_VORBIS)
    find_package(StbVorbis REQUIRED)
endif ()

if (MAKEASOUND_BUILD_FLAC)
    find_package(FLAC REQUIRED)
endif ()

if (PROJECT_IS_TOP_LEVEL)
    include(ExternalFolders)
    cmake_language(DEFER CALL makeasound_group_external_targets)
endif ()

# The vendored VST3 SDK, the fetched CLAP headers and, on macOS, the fetched
# AudioUnitSDK; see ThirdParty/README.md. None where the standalone is the only
# format.
if (MAKEASOUND_BUILD_PLUGIN AND NOT MAKEASOUND_DESCRIBE_BUILD
        AND NOT MAKEASOUND_STANDALONE_ONLY)
    add_subdirectory(ThirdParty)
endif ()

add_subdirectory(Lib)

if (MAKEASOUND_BUILD_ALL AND MAKEASOUND_BUILD_APPS AND MAKEASOUND_BUILD_DEVICES
        AND NOT MAKEASOUND_DESCRIBE_BUILD)
    add_subdirectory(Apps)
endif ()

if (MAKEASOUND_BUILD_ALL AND MAKEASOUND_BUILD_EXAMPLES AND MAKEASOUND_BUILD_PLUGIN)
    add_subdirectory(Plugins)

    if (NOT MAKEASOUND_DESCRIBE_BUILD)
        add_subdirectory(Tools)
    endif ()
elseif (MAKEASOUND_BUILD_STRESSOR AND TARGET MakeASoundValidator)
    add_subdirectory(Tools/Stressor)
endif ()

if (MAKEASOUND_BUILD_ALL AND MAKEASOUND_BUILD_TESTS AND NOT MAKEASOUND_DESCRIBE_BUILD)
    enable_testing()
    add_subdirectory(Tests)
endif ()
