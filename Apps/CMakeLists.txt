set(CMAKE_FOLDER Apps)

find_package(eacp REQUIRED)

# The app that draws needs eacp's UI and GPU modules, wherever eacp builds them.
if (TARGET eacp-ui AND TARGET eacp-gpu)
    set(MAKEASOUND_BUILD_UI_APPS ON)
else ()
    set(MAKEASOUND_BUILD_UI_APPS OFF)
endif ()

# The GPU/UI apps build everywhere eacp draws, iOS included, but not yet on
# Android, where an app has to be an eacp_add_app shared library.
if (MAKEASOUND_BUILD_UI_APPS AND NOT ANDROID)
    add_subdirectory(AudioProbe)
    add_subdirectory(VoiceProbe)
endif ()

# The console demos are desktop-only.
if (NOT IOS AND NOT ANDROID)
    add_subdirectory(Example)
    add_subdirectory(MidiDemo)
endif ()

# The console plugin scanner and the example host, wherever hosting builds (the
# host's window where eacp draws).
if (TARGET MakeASoundHosting)
    add_subdirectory(ScanProtocol)
    add_subdirectory(PluginScanner)
    add_subdirectory(PluginHost)
endif ()
