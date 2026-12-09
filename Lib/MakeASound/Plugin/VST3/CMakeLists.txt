# MakeASoundVST3: the VST3 format, a single-component Adapter over PluginWrapper
# and the vendored SDK.
if (NOT TARGET vst3sdk OR IOS OR MAKEASOUND_STANDALONE_ONLY)
    return()
endif ()

# MakeASoundVST3MIDI: VST3's legacy MIDI events, compiled into the format and into
# the hosting library, which must not link the format. Out of every unity batch,
# so each archive holds it as a lone object and a binary linking both pulls one.
set(legacy_midi ${CMAKE_CURRENT_LIST_DIR}/LegacyMIDI.cpp)
add_library(MakeASoundVST3MIDI INTERFACE)
target_sources(MakeASoundVST3MIDI INTERFACE ${legacy_midi})
target_link_libraries(MakeASoundVST3MIDI INTERFACE MakeASoundCore vst3sdk)
set_source_files_properties(${legacy_midi} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

add_library(MakeASoundVST3 STATIC
        Adapter.cpp
        HostParameters.cpp
        Conversion.cpp
        Text.cpp
        Stream.cpp
        Factory.cpp)

target_link_libraries(MakeASoundVST3
        PUBLIC MakeASoundPlugin vst3sdk
        PRIVATE MakeASoundVST3MIDI)

# The view type and scaling the host hands over, and the run loop it can lend
# (Linux's IRunLoop; nothing elsewhere).
if (APPLE)
    set(platform_view PlugView-macOS.cpp)
    set(platform_loop HostRunLoop-Default.cpp)
elseif (WIN32)
    set(platform_view PlugView-Windows.cpp)
    set(platform_loop HostRunLoop-Default.cpp)
else ()
    set(platform_view PlugView-Linux.cpp)
    set(platform_loop HostRunLoop-Linux.cpp)
endif ()

target_sources(MakeASoundVST3 PRIVATE ${platform_loop})

if (makeasound_editor_views)
    target_sources(MakeASoundVST3 PRIVATE PlugView.cpp ${platform_view})
    target_link_libraries(MakeASoundVST3 PRIVATE MakeASoundPluginUI eacp-graphics)
    target_compile_definitions(MakeASoundVST3 PUBLIC MAKEASOUND_VST3_HAS_VIEW=1)
else ()
    target_sources(MakeASoundVST3 PRIVATE NoPlugView.cpp)
endif ()

# Our GetPluginFactory and the SDK's platform entry. VST3Common.h must open the
# entry's TU.
get_target_property(vst3_main vst3sdk MAKEASOUND_VST3_SDK_MAIN)
_makeasound_add_format_entry(VST3 EntryPoint.cpp "${vst3_main}")

set_target_properties(MakeASoundVST3 PROPERTIES
        MAKEASOUND_VST3_PLIST "${CMAKE_CURRENT_LIST_DIR}/VST3Info.plist.in"
        MAKEASOUND_VST3_PKGINFO "${CMAKE_CURRENT_LIST_DIR}/PkgInfo"
        MAKEASOUND_VST3_LINUX_EXPORTS "${CMAKE_CURRENT_LIST_DIR}/VST3Exports.map")

makeasound_library_settings(MakeASoundVST3)
