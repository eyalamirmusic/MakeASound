# MakeASoundAAX: the AAX format, one AAX_CEffectParameters Adapter over
# PluginWrapper and Avid's AAX SDK, fetched only with MAKEASOUND_BUILD_AAX. Each
# <Name>-AAX module compiles the module id file recorded on this target under its
# own bundle id and name.
if (NOT TARGET aaxsdk)
    if (MAKEASOUND_BUILD_AAX)
        message(STATUS "MakeASoundAAX skipped (needs the AAX SDK, macOS or Windows x64)")
    endif ()

    return()
endif ()

add_library(MakeASoundAAX STATIC
        Adapter.cpp
        Conversion.cpp
        Describe.cpp
        Parameters.cpp
        State.cpp)

target_link_libraries(MakeASoundAAX PUBLIC MakeASoundPlugin aaxsdk)

# HiDPI in Pro Tools for Windows is unverified: eacp scales the child HWND by the
# parent's DPI, while GetViewSize reports the editor's logical size.
if (makeasound_editor_views)
    target_sources(MakeASoundAAX PRIVATE View.cpp)

    if (APPLE)
        target_sources(MakeASoundAAX PRIVATE View-macOS.mm)
        set_source_files_properties(View-macOS.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    elseif (WIN32)
        target_sources(MakeASoundAAX PRIVATE View-Windows.cpp)
    endif ()

    target_link_libraries(MakeASoundAAX PRIVATE MakeASoundPluginUI eacp-graphics)
    target_compile_definitions(MakeASoundAAX PUBLIC MAKEASOUND_AAX_HAS_VIEW=1)
else ()
    target_sources(MakeASoundAAX PRIVATE NoView.cpp)
endif ()

# GetEffectDescriptions with AAX_Init.cpp, and AAX_Exports.cpp. The entry renames
# AAXShutdown around AAX_Init.cpp.
get_target_property(aax_sdk_exports aaxsdk MAKEASOUND_AAX_SDK_EXPORTS)
_makeasound_add_format_entry(AAX EntryPoint.cpp "${aax_sdk_exports}")

set_target_properties(MakeASoundAAX PROPERTIES
        MAKEASOUND_AAX_MODULE_ID "${CMAKE_CURRENT_LIST_DIR}/ModuleId.cpp"
        MAKEASOUND_AAX_EXPORTS "${CMAKE_CURRENT_LIST_DIR}/AAXExports.txt"
        MAKEASOUND_AAX_PLIST "${CMAKE_CURRENT_LIST_DIR}/AAXInfo.plist.in"
        MAKEASOUND_AAX_PKGINFO "${CMAKE_CURRENT_LIST_DIR}/PkgInfo")

makeasound_library_settings(MakeASoundAAX)
