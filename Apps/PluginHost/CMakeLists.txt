# PluginHost: the example plugin host, and the reference for hosting with
# MakeASound (Docs/Hosting.md). PluginHostCore is everything but the windows, so
# the tests drive it headless; the app adds a window on top.
add_library(PluginHostCore STATIC PluginHost.cpp)
target_link_libraries(PluginHostCore PUBLIC
        MakeASound MakeASoundHosting MakeASoundStandaloneCore)
target_include_directories(PluginHostCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_makeasound_target_settings(PluginHostCore)

if (NOT (MAKEASOUND_BUILD_UI_APPS AND TARGET MakeASoundHostedEditor
        AND TARGET MakeASoundStandalone))
    message(STATUS "PluginHost app skipped (needs eacp graphics, the hosted editors and the standalone's settings panel)")
    return()
endif ()

add_executable(PluginHost Main.cpp)

if (LINUX)
    target_sources(PluginHost PRIVATE WindowSystem-Linux.cpp)
else ()
    target_sources(PluginHost PRIVATE WindowSystem-Default.cpp)
endif ()

# Sealed, as every host that loads third-party code should be.
makeasound_enable_hosting(PluginHost)
target_link_libraries(PluginHost PRIVATE
        PluginHostCore MakeASoundScanProtocol MakeASoundHostedEditor
        MakeASoundStandalone eacp-ui)

# A hosted effect gets the capture side.
_makeasound_demo_app(PluginHost
        NAME "MakeASound PluginHost"
        BUNDLE_ID "com.makeasound.pluginhost"
        MIC_USAGE "MakeASound's PluginHost feeds the plugin it hosts from your input.")
