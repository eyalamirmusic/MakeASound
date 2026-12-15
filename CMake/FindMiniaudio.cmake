# miniaudio's single header, built as a static library from the implementation
# TU beside this file. -DCPM_miniaudio_SOURCE=<path> uses a local checkout.
include(CPM)

message(STATUS "Fetching miniaudio (first configure only)...")
CPMAddPackage(
        NAME miniaudio
        # Fork: 0.11.25 + a PulseAudio null-info fix; back to mackron's once released.
        URL https://github.com/eyalamirmusic/miniaudio/archive/4bcbd70610bcc0cd2fed5d9cf733b57d6e54d58d.zip
        DOWNLOAD_ONLY YES
        DOWNLOAD_NO_PROGRESS YES
        QUIET
)

if (IOS)
    set(MINIAUDIO_IMPL_FILE ${CMAKE_CURRENT_LIST_DIR}/MiniAudioImpl.mm)
else ()
    set(MINIAUDIO_IMPL_FILE ${CMAKE_CURRENT_LIST_DIR}/MiniAudioImpl.c)
endif ()

add_library(miniaudio STATIC ${MINIAUDIO_IMPL_FILE})
target_include_directories(miniaudio SYSTEM PUBLIC ${miniaudio_SOURCE_DIR})
set_target_properties(miniaudio PROPERTIES FOLDER External/miniaudio)
silence_target_warnings(miniaudio)

if (APPLE)
    target_link_libraries(miniaudio PRIVATE
            "-framework CoreAudio"
            "-framework CoreFoundation"
            "-framework AudioToolbox")

    # AVFoundation for AVAudioSession; Foundation for NSNotificationCenter, which
    # AVFoundation does not re-export.
    if (IOS)
        target_link_libraries(miniaudio PRIVATE
                "-framework AVFoundation"
                "-framework Foundation")
    endif ()
elseif (WIN32)
    target_link_libraries(miniaudio PRIVATE ole32)
elseif (EMSCRIPTEN)
    # Web Audio through miniaudio's default ScriptProcessor backend: single
    # threaded, so no pthreads, and nothing to dlopen. With
    # MAKEASOUND_WEB_AUDIO_WORKLET the device library's AudioWorklet backend
    # (ma_backend_custom) replaces it.
    if (MAKEASOUND_WEB_AUDIO_WORKLET)
        target_compile_definitions(miniaudio PRIVATE MA_NO_WEBAUDIO)
    endif ()
elseif (UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(miniaudio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif ()
