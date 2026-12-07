set(CMAKE_FOLDER Lib/Plugin)

# MakeASoundPlugin: the SDK-free plugin core; format adapters add their SDK on top.
# eacp-core comes through the core. Public headers still include eacp only where
# they need it (FilePath through Common/FilePath.h), and never a format SDK.
add_library(MakeASoundPlugin STATIC
        Compat/ApvtsXml.cpp
        Compat/JuceIdentity.cpp
        Compat/JuceState.cpp
        Compat/JuceTree.cpp
        Core/BypassDelay.cpp
        Core/Description.cpp
        Core/Editor.cpp
        Core/FourCC.cpp
        Core/Identity.cpp
        Core/Plugin.cpp
        Core/Version.cpp
        Host/PluginWrapper.cpp
        Parameters/Parameter.cpp
        Parameters/FloatParam.cpp
        Parameters/IdPath.cpp
        Parameters/ChoiceParam.cpp
        Parameters/ParameterGroup.cpp
        Parameters/ParameterList.cpp
        Realtime/MessageThread.cpp
        State/StateContext.cpp)

# Only Linux has a message loop a host's run loop can pump.
if (LINUX)
    target_sources(MakeASoundPlugin PRIVATE Realtime/MessageThread-Linux.cpp)
else ()
    target_sources(MakeASoundPlugin PRIVATE Realtime/MessageThread-Default.cpp)
endif ()

# hostProcessName() answers empty on Android, where a zygote child's executable
# is app_process.
if (APPLE OR WIN32 OR LINUX)
    target_sources(MakeASoundPlugin PRIVATE Core/HostProcess.cpp)
else ()
    target_sources(MakeASoundPlugin PRIVATE Core/HostProcess-Default.cpp)
endif ()

# The core, not the device library: only the standalone format links MakeASound.
target_link_libraries(MakeASoundPlugin PUBLIC MakeASoundCore)
makeasound_library_settings(MakeASoundPlugin)

# MakeASound<Format>Entry: the module entry every <Name>-<Format> links as
# objects, which an archive would let the linker drop. Never a unity build: each
# entry TU sets its SDK's headers up itself.
function(_makeasound_add_format_entry format)
    set(target MakeASound${format}Entry)
    add_library(${target} OBJECT ${ARGN})
    target_link_libraries(${target} PRIVATE MakeASound${format})
    set_target_properties(${target} PROPERTIES
            UNITY_BUILD OFF
            POSITION_INDEPENDENT_CODE ON
            INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endfunction()

add_subdirectory(UI)

# Each format links its editor view or that view's null twin, picked here.
if (TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
    set(makeasound_editor_views ON)
else ()
    set(makeasound_editor_views OFF)
    message(STATUS "MakeASound plugin formats: no editor views (eacp graphics not built)")
endif ()

# The host sub-build of an iOS tree needs only AU/'s MakeASoundAUDescribe, and
# the UI tier for a core whose editor is drawn with eacp-ui.
if (MAKEASOUND_DESCRIBE_BUILD)
    add_subdirectory(AU)
else ()
    add_subdirectory(Standalone)
    add_subdirectory(VST3)
    add_subdirectory(CLAP)
    add_subdirectory(AU)
    add_subdirectory(AUv3)
    add_subdirectory(AAX)
endif ()

include(MakeASoundPlugin)
include(MakeASoundAllocationTests)
