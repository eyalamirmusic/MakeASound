# MakeASoundStandaloneCore: a plugin run without a host and without a window,
# over the plugin core and the device library. Where a JUCE build of the plugin
# kept its standalone settings, one TU per platform JUCE names a folder for.
if (NOT TARGET MakeASound)
    return()
endif ()

if (APPLE)
    set(juceSettingsPath JuceSettingsPath-Apple.cpp)
elseif (WIN32)
    set(juceSettingsPath JuceSettingsPath-Windows.cpp)
elseif (LINUX)
    set(juceSettingsPath JuceSettingsPath-Linux.cpp)
else ()
    set(juceSettingsPath JuceSettingsPath-Default.cpp)
endif ()

# The web's file system is in memory: there the settings live in IndexedDB,
# mounted under the app support root before main() and written after each save.
if (EMSCRIPTEN)
    set(persistentStorage PersistentStorage-Web.cpp)
else ()
    set(persistentStorage PersistentStorage-Default.cpp)
endif ()

add_library(MakeASoundStandaloneCore STATIC
        StandaloneProcessor.cpp
        MidiSender.cpp
        Settings.cpp
        ${persistentStorage}
        ${juceSettingsPath}
        StandaloneHost.cpp
        StandaloneHostDefault.cpp)

target_link_libraries(MakeASoundStandaloneCore PUBLIC MakeASoundPlugin MakeASound)

if (EMSCRIPTEN)
    # The pre-js mounts IDBFS whether or not the library's sync is linked.
    set(storageScript "${CMAKE_CURRENT_LIST_DIR}/PersistentStorage-Web.pre.js")
    set(storageLibrary "${CMAKE_CURRENT_LIST_DIR}/PersistentStorage-Web.js")
    target_link_options(MakeASoundStandaloneCore INTERFACE
            -lidbfs.js "SHELL:--pre-js \"${storageScript}\""
            "SHELL:--js-library \"${storageLibrary}\"")
    set_property(TARGET MakeASoundStandaloneCore APPEND PROPERTY
            INTERFACE_LINK_DEPENDS "${storageScript}" "${storageLibrary}")
endif ()

# Each in a TU of its own, out of the batch, so linking it pulls in no
# StandaloneHost default constructor, which needs a describeModule():
# Apps/PluginHost links Settings.cpp alone (with the storage it saves through),
# and an app that builds its plugin itself needs no describeModule()
# (Tests/StandaloneLink).
set_source_files_properties(Settings.cpp ${persistentStorage}
        StandaloneHostDefault.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

makeasound_library_settings(MakeASoundStandaloneCore)

# MakeASoundStandalone: the default app, the core's host with its editor and the
# settings panel over eacp's window tier. A <Name>-Standalone executable links
# it, built from the main file recorded on the target, and Apps/PluginHost does
# for SettingsPanel alone.
if (NOT makeasound_editor_views)
    return()
endif ()

if (IOS OR ANDROID)
    set(shell StandaloneApp-Mobile.cpp ScreenPages.cpp)
elseif (EMSCRIPTEN)
    set(shell StandaloneApp-Web.cpp ScreenPages.cpp)
elseif (WIN32)
    set(shell StandaloneApp-Desktop.cpp AppCommands.cpp AppMenu-Windows.cpp)
else ()
    set(shell StandaloneApp-Desktop.cpp AppCommands.cpp AppMenu-Default.cpp)
endif ()

if (WIN32)
    set(deviceEnumeration ScopedDeviceEnumeration-Windows.cpp)
    makeasound_isolate_windows_sources(${deviceEnumeration})
else ()
    set(deviceEnumeration ScopedDeviceEnumeration-Default.cpp)
endif ()

add_library(MakeASoundStandalone STATIC
        TypingKeyboard.cpp
        DeviceScanner.cpp
        ${deviceEnumeration}
        SettingsPanel.cpp
        EditorWindow.cpp
        StandaloneApp.cpp
        ${shell})

target_link_libraries(MakeASoundStandalone PUBLIC
        MakeASoundStandaloneCore MakeASoundPluginUI eacp-graphics)

set_target_properties(MakeASoundStandalone PROPERTIES
        MAKEASOUND_STANDALONE_MAIN "${CMAKE_CURRENT_LIST_DIR}/StandaloneMain.cpp")

# Out of the batch for the same reason: the host links the panel without
# StandaloneApp.
set_source_files_properties(SettingsPanel.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# The shell constructs StandaloneHost(), which needs describeModule(): an app
# with its own shell that links the typing keyboard or the editor window must
# not pull it in.
set_source_files_properties(${shell} StandaloneApp.cpp PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON)

makeasound_library_settings(MakeASoundStandalone)
