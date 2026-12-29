set(CMAKE_FOLDER Apps)

if (TARGET eacp-ui AND TARGET eacp-gpu)
    set(MAKEASOUND_BUILD_UI_APPS ON)
else ()
    set(MAKEASOUND_BUILD_UI_APPS OFF)
endif ()

# A demo app's bundle, its GUI subsystem, our settings, and the microphone usage
# string its capture side needs on Apple. EACP_DEFAULTS adds eacp's default
# target settings (its warnings and default plist template) as well.
function(_makeasound_demo_app target)
    cmake_parse_arguments(PARSE_ARGV 1 APP "EACP_DEFAULTS" "NAME;BUNDLE_ID;MIC_USAGE" "")
    set_target_properties(${target} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME "${APP_NAME}"
            MACOSX_BUNDLE_GUI_IDENTIFIER ${APP_BUNDLE_ID}
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${APP_BUNDLE_ID})

    eacp_set_gui_subsystem(${target})

    if (APP_EACP_DEFAULTS)
        set_default_target_setting(${target})
    endif ()

    eacp_add_plist_entries(${target} NSMicrophoneUsageDescription "${APP_MIC_USAGE}")
    set_makeasound_target_settings(${target})
endfunction()

# Not yet on Android, where an app has to be an eacp_add_app shared library, nor
# on the web, where it has to be an eacp_web_executable.
if (MAKEASOUND_BUILD_UI_APPS AND NOT ANDROID AND NOT EMSCRIPTEN)
    add_subdirectory(AudioProbe)
    add_subdirectory(VoiceProbe)

    if (TARGET MakeASoundSpeech)
        add_subdirectory(SpeechProbe)
    endif ()
endif ()

# Console apps that block in main(), which a page cannot.
if (NOT IOS AND NOT ANDROID AND NOT EMSCRIPTEN)
    add_subdirectory(Example)
    add_subdirectory(MidiDemo)
endif ()

if (TARGET MakeASoundHosting)
    add_subdirectory(ScanProtocol)
    add_subdirectory(PluginScanner)
    add_subdirectory(PluginHost)
endif ()
