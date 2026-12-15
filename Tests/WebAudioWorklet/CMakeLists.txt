# WorkletSmoke: the AudioWorklet backend in headless Chrome, served cross-origin
# isolated by Serve.mjs, muted and playing silence. Registered only where eacp
# found a Chrome (EACP_WEB_CHROME).
add_executable(WorkletSmoke WorkletSmoke.cpp)
target_link_libraries(WorkletSmoke PRIVATE MakeASound)
set_makeasound_target_settings(WorkletSmoke)

set(smokeLibrary "${CMAKE_CURRENT_SOURCE_DIR}/WorkletSmoke.js")
target_link_options(WorkletSmoke PRIVATE
        -sEXIT_RUNTIME=0
        -sASSERTIONS=1
        -sENVIRONMENT=web,worker
        "SHELL:--js-library \"${smokeLibrary}\"")
set_property(TARGET WorkletSmoke APPEND PROPERTY LINK_DEPENDS "${smokeLibrary}")

configure_file(WorkletSmoke.html WorkletSmoke.html COPYONLY)

if (EACP_WEB_CHROME)
    add_test(NAME WebAudioWorklet/playsInChrome
            COMMAND ${EACP_WEB_TEST_NODE} "${CMAKE_CURRENT_SOURCE_DIR}/Serve.mjs"
                    "$<TARGET_FILE_DIR:WorkletSmoke>" WorkletSmoke.html
                    "${EACP_WEB_CHROME}" 60)
endif ()
