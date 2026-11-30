# MakeASoundAAX: the AAX format, one AAX_CEffectParameters Adapter over
# PluginWrapper and Avid's AAX SDK, which is fetched only with MAKEASOUND_BUILD_AAX.
# Each <Name>-AAX module links it and MakeASoundAAXEntry, the SDK's ACF glue,
# whose objects an archive would let the linker drop, and compiles the module id
# file recorded on this target under its own bundle id and name.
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

# The view TUs or their null twin define createAAXView and hasAAXView, so the
# choice is made here at link time; the native container type is per platform.
# HiDPI in Pro Tools for Windows is unverified: eacp scales the child HWND by the
# parent's DPI, while GetViewSize reports the editor's logical size.
if (TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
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
    message(STATUS "MakeASoundAAX: no editor view (eacp graphics not built)")
endif ()

# GetEffectDescriptions with AAX_Init.cpp, and AAX_Exports.cpp, compiled once for
# every module. Out of unity: the entry renames AAXShutdown around AAX_Init.cpp.
get_target_property(aax_sdk_exports aaxsdk MAKEASOUND_AAX_SDK_EXPORTS)
add_library(MakeASoundAAXEntry OBJECT EntryPoint.cpp "${aax_sdk_exports}")
target_link_libraries(MakeASoundAAXEntry PRIVATE MakeASoundAAX)
set_target_properties(MakeASoundAAXEntry PROPERTIES
        UNITY_BUILD OFF
        POSITION_INDEPENDENT_CODE ON
        INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

set_target_properties(MakeASoundAAX PROPERTIES
        MAKEASOUND_AAX_MODULE_ID "${CMAKE_CURRENT_LIST_DIR}/ModuleId.cpp"
        MAKEASOUND_AAX_EXPORTS "${CMAKE_CURRENT_LIST_DIR}/AAXExports.txt"
        MAKEASOUND_AAX_PLIST "${CMAKE_CURRENT_LIST_DIR}/AAXInfo.plist.in"
        MAKEASOUND_AAX_PKGINFO "${CMAKE_CURRENT_LIST_DIR}/PkgInfo")

if (MAKEASOUND_UNITY_BUILD)
    set_target_properties(MakeASoundAAX PROPERTIES UNITY_BUILD ON)
endif ()

set_makeasound_target_settings(MakeASoundAAX)
