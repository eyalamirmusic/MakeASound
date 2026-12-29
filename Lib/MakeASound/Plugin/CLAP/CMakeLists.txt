# MakeASoundCLAP: the CLAP format, an Adapter over PluginWrapper and the CLAP C
# headers (no clap-helpers). Each <Name>-CLAP module compiles the module id file
# recorded on this target under its own MAKEASOUND_CLAP_BUNDLE_ID. Only with
# MAKEASOUND_BUILD_CLAP: a consumer's own `clap` target alone builds no format.
if (NOT MAKEASOUND_BUILD_CLAP OR NOT TARGET clap OR IOS
        OR MAKEASOUND_STANDALONE_ONLY)
    return()
endif ()

add_library(MakeASoundCLAP STATIC
        Adapter.cpp
        Events.cpp
        Factory.cpp
        Params.cpp
        Ports.cpp
        Presets.cpp
        State.cpp)

target_link_libraries(MakeASoundCLAP PUBLIC MakeASoundPlugin clap)

# The message loop pumped from the host's (Linux's posix-fd-support or a timer).
if (LINUX)
    target_sources(MakeASoundCLAP PRIVATE Posix-Linux.cpp)
else ()
    target_sources(MakeASoundCLAP PRIVATE Posix-Default.cpp)
endif ()

if (APPLE)
    set(platform_gui Gui-macOS.cpp)
elseif (WIN32)
    set(platform_gui Gui-Windows.cpp)
else ()
    set(platform_gui Gui-Linux.cpp)
endif ()

if (makeasound_editor_views)
    target_sources(MakeASoundCLAP PRIVATE Gui.cpp ${platform_gui})
    target_link_libraries(MakeASoundCLAP PRIVATE MakeASoundPluginUI eacp-graphics)
    target_compile_definitions(MakeASoundCLAP PUBLIC MAKEASOUND_CLAP_HAS_GUI=1)
else ()
    target_sources(MakeASoundCLAP PRIVATE NoGui.cpp)
endif ()

_makeasound_add_format_entry(CLAP EntryPoint.cpp)

# The VST3's PkgInfo, byte for byte the same (BNDL????).
set_target_properties(MakeASoundCLAP PROPERTIES
        MAKEASOUND_CLAP_MODULE_ID "${CMAKE_CURRENT_LIST_DIR}/ModuleId.cpp"
        MAKEASOUND_CLAP_PLIST "${CMAKE_CURRENT_LIST_DIR}/CLAPInfo.plist.in"
        MAKEASOUND_CLAP_PKGINFO "${CMAKE_CURRENT_LIST_DIR}/../VST3/PkgInfo"
        MAKEASOUND_CLAP_MAC_EXPORTS "${CMAKE_CURRENT_LIST_DIR}/CLAPExports.txt"
        MAKEASOUND_CLAP_LINUX_EXPORTS "${CMAKE_CURRENT_LIST_DIR}/CLAPExports.map")

makeasound_library_settings(MakeASoundCLAP)
