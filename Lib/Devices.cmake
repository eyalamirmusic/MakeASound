# MakeASound: the device library, audio over miniaudio and MIDI over the platform's
# own API, on top of MakeASoundCore. Included only with MAKEASOUND_BUILD_DEVICES.

add_library(MakeASound STATIC
        MakeASound/Devices/AudioSession.cpp
        MakeASound/Devices/DeviceInfo.cpp
        MakeASound/Devices/DeviceManager.cpp
        MakeASound/Devices/DeviceWatcher.cpp
        MakeASound/Devices/EndpointSource.cpp
        MakeASound/Devices/VoiceProcessing.cpp
        MakeASound/Devices/Engine.cpp
        MakeASound/MiniAudio/MiniAudio-Backend.cpp
        MakeASound/MiniAudio/MiniAudioDeviceManager.cpp
        MakeASound/MIDI/MidiBackend.cpp
        MakeASound/MIDI/MidiInputPipe.cpp
        MakeASound/MIDI/MidiPortRegistry.cpp
        MakeASound/MIDI/MidiManager.cpp
        MakeASound/MIDI/MidiBlockSync.cpp
        MakeASound/UI/Dropdown.cpp
        MakeASound/UI/UIDeviceManager.cpp
        MakeASound/UI/UIMidiManager.cpp)

add_library(MakeASound::Devices ALIAS MakeASound)

# The CoreAudio HAL is macOS-only; iOS answers the same questions from
# AVAudioSession instead.
if(IOS)
    target_sources(MakeASound PRIVATE
            MakeASound/Devices/DeviceQueriesIOS.mm
            MakeASound/Devices/AudioSession-iOS.mm)
    target_link_libraries(MakeASound PRIVATE "-framework AVFoundation")
elseif(APPLE)
    target_sources(MakeASound PRIVATE
            MakeASound/Devices/DeviceQueries.mm
            MakeASound/Devices/AudioSession-Default.cpp)
    target_link_libraries(MakeASound PRIVATE "-framework CoreAudio")
elseif(ANDROID)
    # Android's session is the RECORD_AUDIO runtime permission, which eacp-core
    # asks the activity for.
    target_sources(MakeASound PRIVATE
            MakeASound/Devices/DeviceQueries.cpp
            MakeASound/Devices/NativeFormat-Default.cpp
            MakeASound/Devices/AudioSession-Android.cpp)
elseif(EMSCRIPTEN)
    # The format from one AudioContext asked once, and a session that lets the
    # page's next gesture start a stream the browser opened suspended.
    target_sources(MakeASound PRIVATE
            MakeASound/Devices/DeviceQueries.cpp
            MakeASound/Devices/NativeFormat-Web.cpp
            MakeASound/Devices/AudioSession-Web.cpp)

    set(devicesWebLibrary "${CMAKE_CURRENT_LIST_DIR}/MakeASound/Devices/Devices-Web.js")
    target_link_options(MakeASound INTERFACE
            "SHELL:--js-library \"${devicesWebLibrary}\"")
    set_property(TARGET MakeASound APPEND PROPERTY
            INTERFACE_LINK_DEPENDS "${devicesWebLibrary}")
else()
    target_sources(MakeASound PRIVATE
            MakeASound/Devices/DeviceQueries.cpp
            MakeASound/Devices/NativeFormat-Default.cpp
            MakeASound/Devices/AudioSession-Default.cpp)
endif()

# DeviceWatcher's events; without any, only its refresh() finds changes.
if(APPLE AND NOT IOS)
    target_sources(MakeASound PRIVATE MakeASound/Devices/DeviceEvents-macOS.cpp)
elseif(WIN32)
    target_sources(MakeASound PRIVATE MakeASound/Devices/DeviceEvents-Windows.cpp)
    makeasound_isolate_windows_sources(MakeASound/Devices/DeviceEvents-Windows.cpp)
    target_link_libraries(MakeASound PRIVATE ole32)
else()
    target_sources(MakeASound PRIVATE MakeASound/Devices/DeviceEvents-Default.cpp)
endif()

# A backend of our own, beside miniaudio's, as its ma_backend_custom. On the web
# it is an AudioWorklet, which needs shared memory, so only an executable that
# is THREADS (eacp_web_executable, which sets EACP_WEB_THREADS and links
# -pthread) gets it: MakeASoundWebAudioWorklet's objects, whose strong
# definitions replace the library's weak "none" (CustomBackend-Web.cpp), and the
# -sAUDIO_WORKLET link its symbols need. Objects rather than an archive, since a
# weak definition already satisfies the linker. miniaudio's ScriptProcessor
# backend stays in every executable, as the fallback. Elsewhere there is none.
if(EMSCRIPTEN)
    target_sources(MakeASound PRIVATE MakeASound/MiniAudio/CustomBackend-Web.cpp)

    # eacp refuses a THREADS executable without EACP_WEB_ATOMICS, which leaves
    # the worklet nothing to be linked into.
    if (EACP_WEB_ATOMICS)
        add_library(MakeASoundWebAudioWorklet OBJECT
                MakeASound/MiniAudio/CustomBackend-WebAudioWorklet.cpp)
        target_link_libraries(MakeASoundWebAudioWorklet PRIVATE
                MakeASoundCore miniaudio)
        makeasound_library_settings(MakeASoundWebAudioWorklet)
        add_dependencies(MakeASound MakeASoundWebAudioWorklet)

        set(workletWebLibrary
                "${CMAKE_CURRENT_LIST_DIR}/MakeASound/MiniAudio/CustomBackend-WebAudioWorklet.js")
        set(isThreads "$<BOOL:$<TARGET_PROPERTY:EACP_WEB_THREADS>>")

        target_link_libraries(MakeASound INTERFACE
                "$<${isThreads}:$<TARGET_OBJECTS:MakeASoundWebAudioWorklet>>")
        target_link_options(MakeASound INTERFACE
                "$<${isThreads}:-sAUDIO_WORKLET;-sWASM_WORKERS;-Wno-pthreads-mem-growth>"
                "$<${isThreads}:SHELL:--js-library \"${workletWebLibrary}\">")
        set_property(TARGET MakeASound APPEND PROPERTY
                INTERFACE_LINK_DEPENDS "${workletWebLibrary}")
    endif ()
else()
    target_sources(MakeASound PRIVATE MakeASound/MiniAudio/CustomBackend-Default.cpp)
endif()

# Only iOS's session is interrupted. miniaudio watches it too, but never says
# whether to resume, so the backend has its own observer.
if(IOS)
    target_sources(MakeASound PRIVATE MakeASound/Devices/SessionInterruptions-iOS.mm)

    # Its observer token is an ObjC member, which needs ARC to keep it alive.
    set_source_files_properties(MakeASound/Devices/SessionInterruptions-iOS.mm
            PROPERTIES COMPILE_OPTIONS -fobjc-arc
            SKIP_UNITY_BUILD_INCLUSION ON)
else()
    target_sources(MakeASound PRIVATE MakeASound/Devices/SessionInterruptions-Default.cpp)
endif()

# Voice processing (echo cancellation) is a stream backend beside miniaudio: a
# VoiceProcessingIO unit on Apple; elsewhere such a config fails with
# NOT_SUPPORTED.
if(APPLE)
    target_sources(MakeASound PRIVATE
            MakeASound/VoiceIO/VoiceIODeviceManager.cpp
            MakeASound/VoiceIO/VoiceIO-Factory.cpp)
    target_link_libraries(MakeASound PRIVATE "-framework AudioToolbox")

    if(IOS)
        target_sources(MakeASound PRIVATE MakeASound/VoiceIO/VoiceIOPlatform-iOS.mm)

        # Its observer tokens are held in a std::vector, which needs ARC to keep
        # them alive; the rest of the library's Objective-C is not ARC.
        set_source_files_properties(MakeASound/VoiceIO/VoiceIOPlatform-iOS.mm
                PROPERTIES COMPILE_OPTIONS -fobjc-arc
                SKIP_UNITY_BUILD_INCLUSION ON)
    else()
        target_sources(MakeASound PRIVATE
                MakeASound/VoiceIO/VoiceIOPlatform-macOS.cpp)
    endif()
else()
    target_sources(MakeASound PRIVATE MakeASound/VoiceIO/NullVoiceIO-Factory.cpp)
endif()

# The null backend's class is built everywhere, so its tests run on every
# platform; only its factory decides whether the façade gets it.
target_sources(MakeASound PRIVATE MakeASound/NullMIDI/NullMidiManager.cpp)

if (MAKEASOUND_MIDI_BACKEND STREQUAL "Null")
    set(makeasound_midi_backend Null)
elseif (NOT MAKEASOUND_MIDI_BACKEND STREQUAL "Auto")
    message(FATAL_ERROR
            "MAKEASOUND_MIDI_BACKEND is '${MAKEASOUND_MIDI_BACKEND}'; use Auto or Null")
elseif (APPLE)
    set(makeasound_midi_backend CoreMIDI)
elseif (WIN32)
    set(makeasound_midi_backend WinMIDI)
elseif (LINUX)
    set(makeasound_midi_backend ALSA)
else ()
    set(makeasound_midi_backend Null)
endif ()

# The tests pick their backend-specific suites from this.
set_property(GLOBAL PROPERTY MAKEASOUND_MIDI_BACKEND_IN_USE ${makeasound_midi_backend})
message(STATUS "MakeASound MIDI backend: ${makeasound_midi_backend}")

if (makeasound_midi_backend STREQUAL "CoreMIDI")
    target_sources(MakeASound PRIVATE
            MakeASound/CoreMIDI/CoreMIDI-Backend.cpp
            MakeASound/CoreMIDI/CoreMIDIManager.cpp
            MakeASound/CoreMIDI/CoreMIDI-Factory.cpp)
    target_link_libraries(MakeASound PRIVATE
            "-framework CoreMIDI"
            "-framework CoreFoundation")
elseif (makeasound_midi_backend STREQUAL "WinMIDI")
    target_sources(MakeASound PRIVATE
            MakeASound/WinMIDI/WinMIDI-Backend.cpp
            MakeASound/WinMIDI/WinMidiManager.cpp
            MakeASound/WinMIDI/WinMIDI-Factory.cpp)

    # On the target rather than only in the header: in a unity build, windows.h
    # getting in first without them would leave min/max as macros for the blob.
    target_compile_definitions(MakeASound PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(MakeASound PRIVATE winmm)
elseif (makeasound_midi_backend STREQUAL "ALSA")
    find_package(ALSA REQUIRED)
    find_package(Threads REQUIRED)

    target_sources(MakeASound PRIVATE
            MakeASound/ALSA/ALSA-Backend.cpp
            MakeASound/ALSA/ALSAMidiManager.cpp
            MakeASound/ALSA/ALSA-Factory.cpp)
    target_link_libraries(MakeASound PRIVATE ALSA::ALSA Threads::Threads)
else ()
    target_sources(MakeASound PRIVATE MakeASound/NullMIDI/NullMIDI-Factory.cpp)
endif ()

target_link_libraries(MakeASound
        PUBLIC MakeASoundCore
        PRIVATE miniaudio)
makeasound_library_settings(MakeASound)
