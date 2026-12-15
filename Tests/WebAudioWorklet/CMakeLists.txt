# WebAudioSmoke: the web's audio backends in headless Chrome, served
# cross-origin isolated by Serve.mjs, muted, into a fake output, playing
# silence. Built as a one-thread executable (miniaudio's ScriptProcessor) and as
# a THREADS one (the AudioWorklet backend, and its fallback with ?refuse).
# Registered only where eacp found a Chrome (EACP_WEB_CHROME).
set(smokeLibrary "${CMAKE_CURRENT_SOURCE_DIR}/WebAudioSmoke.js")

function(_makeasound_web_audio_smoke target)
    cmake_parse_arguments(SMOKE "THREADS" "" "" ${ARGN})

    add_executable(${target} WebAudioSmoke.cpp)
    target_link_libraries(${target} PRIVATE MakeASound)
    set_makeasound_target_settings(${target})

    # What eacp_web_executable(THREADS) does, without its page and launcher:
    # -pthread, and the property the device library links the worklet by.
    if (SMOKE_THREADS)
        target_link_libraries(${target} PRIVATE eacp-web-threads)
        set_target_properties(${target} PROPERTIES EACP_WEB_THREADS TRUE)
    endif ()

    target_link_options(${target} PRIVATE
            -sEXIT_RUNTIME=0
            -sASSERTIONS=1
            "SHELL:--js-library \"${smokeLibrary}\"")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${smokeLibrary}")

    set(SMOKE_TARGET ${target})
    configure_file(WebAudioSmoke.html ${target}.html @ONLY)
endfunction()

_makeasound_web_audio_smoke(WebAudioSmoke)
_makeasound_web_audio_smoke(WebAudioSmokeThreads THREADS)

function(_makeasound_web_audio_smoke_test name target page)
    if (NOT EACP_WEB_CHROME)
        return()
    endif ()

    add_test(NAME ${name}
            COMMAND ${EACP_WEB_TEST_NODE} "${CMAKE_CURRENT_SOURCE_DIR}/Serve.mjs"
                    "$<TARGET_FILE_DIR:${target}>" ${page}
                    "${EACP_WEB_CHROME}" 60)
endfunction()

_makeasound_web_audio_smoke_test(WebAudio/scriptProcessorWithoutThreads
        WebAudioSmoke WebAudioSmoke.html)
_makeasound_web_audio_smoke_test(WebAudio/audioWorkletWithThreads
        WebAudioSmokeThreads WebAudioSmokeThreads.html)
_makeasound_web_audio_smoke_test(WebAudio/scriptProcessorWhenTheWorkletFails
        WebAudioSmokeThreads "WebAudioSmokeThreads.html?refuse")
