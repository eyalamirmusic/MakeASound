# MakeASoundAUDescribe: the component's description, both plists, the host's view
# of a parameter, the v2 view's placement geometry and the ClassInfo state
# reader. SDK-free and C++20, so the
# AUv3 adapter uses it on iOS too.
if (NOT APPLE)
    return()
endif ()

add_library(MakeASoundAUDescribe STATIC
        ClassInfoState.cpp
        ComponentType.cpp
        HostParameters.cpp
        Plist.cpp
        ViewPlacement.cpp)
target_link_libraries(MakeASoundAUDescribe PUBLIC MakeASoundPlugin
        "-framework AudioToolbox" "-framework CoreFoundation")
makeasound_library_settings(MakeASoundAUDescribe)

# The main of <Name>-Describe, which an iOS tree's host sub-build links against
# the plugin's core to write the AUv3 app extension's Info.plist.
set_target_properties(MakeASoundAUDescribe PROPERTIES
        MAKEASOUND_AU_DESCRIBE_MAIN "${CMAKE_CURRENT_LIST_DIR}/DescribeMain.cpp")

# MakeASoundAU: the AU format, one MusicDeviceBase Adapter over PluginWrapper and
# Apple's AudioUnitSDK. Each <Name>-AU module compiles the view file recorded on
# this target, since the view's Objective-C classes are named per module. That
# file is a thin shell: the view's state and behaviour are CocoaView.mm's,
# compiled once here, so a module costs only the classes.
if (NOT TARGET ausdk)
    return()
endif ()

add_library(MakeASoundAU STATIC
        Adapter.cpp
        Conversion.cpp
        State.cpp)

target_link_libraries(MakeASoundAU PUBLIC MakeASoundPlugin MakeASoundAUDescribe ausdk)

if (makeasound_editor_views)
    set(view_source "${CMAKE_CURRENT_LIST_DIR}/CocoaUI.mm")
    set(view_libraries MakeASoundPluginUI eacp-graphics "-framework Cocoa")
    target_compile_definitions(MakeASoundAU PUBLIC MAKEASOUND_AU_HAS_VIEW=1)

    target_sources(MakeASoundAU PRIVATE CocoaView.mm)
    target_link_libraries(MakeASoundAU PRIVATE ${view_libraries})
    target_compile_options(MakeASoundAU PRIVATE
            $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)

    # The SDK's headers include <expected>, in the view's Objective-C++ too.
    set_target_properties(MakeASoundAU PROPERTIES OBJCXX_STANDARD 23)
else ()
    set(view_source "${CMAKE_CURRENT_LIST_DIR}/NoCocoaUI.cpp")
    set(view_libraries "")
endif ()

# The factory and the plist writer.
_makeasound_add_format_entry(AU EntryPoint.cpp)

set_target_properties(MakeASoundAU PROPERTIES
        MAKEASOUND_AU_EXPORTS "${CMAKE_CURRENT_LIST_DIR}/AUExports.txt"
        MAKEASOUND_AU_PKGINFO "${CMAKE_CURRENT_LIST_DIR}/../VST3/PkgInfo"
        MAKEASOUND_AU_VIEW_SOURCE "${view_source}"
        MAKEASOUND_AU_VIEW_LIBRARIES "${view_libraries}")

# One tool for every module: it loads the module it is given and calls the
# MakeASoundAUWritePlist the module exports.
add_executable(MakeASoundAUPlistGen PlistGen.cpp)
set_makeasound_target_settings(MakeASoundAUPlistGen)

makeasound_library_settings(MakeASoundAU)
