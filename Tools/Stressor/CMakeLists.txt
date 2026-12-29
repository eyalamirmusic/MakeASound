# Stressor: validates plugins with MakeASoundValidator's tests, each test (or
# each plugin) in a worker process, which is this binary relaunched. One binary
# is the command line, its own validation and scan workers, and the eacp GUI
# (`Stressor gui`).
#
#   StressorCore   the session (one run, from options to reports), the
#                     scheduler, the worker protocol, the command line, the
#                     external validators (auval, Steinberg's VST 3
#                     validator) and the GUI's graphics-free model
#                     (GuiModel), for Main.cpp and the window
#   StressorEditors the editor tests' windows, with eacp graphics
#   StressorUI     the window of `Stressor gui`, the one part with eacp's UI
#   Stressor       the executable: Main.cpp over the core; an app bundle with
#                     LSUIElement on macOS; its version and identity, also in
#                     StressorRelease.json in the build tree for deploy tools
#   StressorVST3Validator Steinberg's validator (VST3Validator.cmake), linked
#                     into Stressor and run in a worker, with
#                     MAKEASOUND_BUILD_VST3_VALIDATOR only
#
# The libraries link MakeASoundValidator INTERFACE only: it carries
# ScopedMemoryAllocations' interposers as INTERFACE sources, which belong in the
# executable alone. They are unity builds under MAKEASOUND_UNITY_BUILD
# (makeasound_library_settings), so a file's helpers stay in its anonymous
# namespace only while no other file of the target has one of the same name.

# Apps/ is not always configured.
if (NOT TARGET MakeASoundScanProtocol)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../Apps/ScanProtocol
            ${CMAKE_CURRENT_BINARY_DIR}/ScanProtocol)
endif ()

add_library(StressorCore STATIC
        Source/App.cpp
        Source/CommandLine.cpp
        Source/Discovery.cpp
        Source/External.cpp
        Source/GuiModel.cpp
        Source/LiveStatus.cpp
        Source/Scheduler.cpp
        Source/Session.cpp
        Source/ToolOptions.cpp
        Source/WorkerProtocol.cpp)

# Shell quoting (CommandLineToArgvW's rules or POSIX sh's), the timer
# resolution, and the terminal's width for the live status line.
if (WIN32)
    target_sources(StressorCore PRIVATE
            Source/CommandLineQuoting-Windows.cpp
            Source/LiveStatus-Windows.cpp
            Source/TimerResolution-Windows.cpp)
    makeasound_isolate_windows_sources(Source/TimerResolution-Windows.cpp
            Source/LiveStatus-Windows.cpp)
    target_link_libraries(StressorCore PRIVATE winmm)
else ()
    target_sources(StressorCore PRIVATE
            Source/CommandLineQuoting-Default.cpp
            Source/LiveStatus-Default.cpp
            Source/TimerResolution-Default.cpp)
endif ()

# auval exists only on macOS.
if (APPLE)
    target_sources(StressorCore PRIVATE Source/External-macOS.cpp)
else ()
    target_sources(StressorCore PRIVATE Source/External-Default.cpp)
endif ()

# Whether Stressor has Steinberg's validator built in; without it, a run that
# asks for the "vst3 validator" job reports it skipped.
if (MAKEASOUND_BUILD_VST3_VALIDATOR AND TARGET vst3sdk-hosting)
    include(${CMAKE_CURRENT_SOURCE_DIR}/VST3Validator.cmake)
    set(stressor_vst3_validator true)
else ()
    set(stressor_vst3_validator false)
endif ()

target_compile_definitions(StressorCore PRIVATE
        "STRESSOR_VST3_VALIDATOR=${stressor_vst3_validator}")

target_include_directories(StressorCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(StressorCore
        PUBLIC MakeASoundHosting MakeASoundScanProtocol
        INTERFACE MakeASoundValidator)
makeasound_library_settings(StressorCore)

# The --help text, embedded. The ResEmbed runtime key is the file's basename, so
# the files must keep their names.
res_embed_add(StressorCore
        FILES     Resources/Description.txt
                  Resources/Epilogue.txt
        NAMESPACE StressorHelp
        CATEGORY  StressorHelp)

# StressorEditors: the editor tests' windows (EditorWindows.h), apart from the
# core so only what shows editors links graphics; without the hosted editors,
# only the reason there are none.
add_library(StressorEditors STATIC)

if (TARGET MakeASoundHostedEditor)
    target_sources(StressorEditors PRIVATE Source/EditorWindows-On.cpp)

    if (WIN32)
        target_sources(StressorEditors PRIVATE
                Source/EditorWindowsPlatform-Windows.cpp)
        makeasound_isolate_windows_sources(Source/EditorWindowsPlatform-Windows.cpp)
    elseif (LINUX)
        target_sources(StressorEditors PRIVATE
                Source/EditorWindowsPlatform-Linux.cpp)
    else ()
        target_sources(StressorEditors PRIVATE
                Source/EditorWindowsPlatform-Default.cpp)
    endif ()

    target_link_libraries(StressorEditors PRIVATE
            MakeASoundHostedEditor eacp-graphics)
else ()
    target_sources(StressorEditors PRIVATE Source/EditorWindows-Off.cpp)
endif ()

target_include_directories(StressorEditors PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(StressorEditors
        PUBLIC MakeASoundHosting
        INTERFACE MakeASoundValidator)
makeasound_library_settings(StressorEditors)

# `Stressor gui [<plugin>]` (Source/GuiCommand.h): recognised in the core,
# graphics-free, so the tests read it without a display.
target_sources(StressorCore PRIVATE Source/GuiCommand.cpp)

# StressorUI: the window (Source/UI/), the one target of the tool linking eacp's
# UI; without it, only the reason there is no window. A window exists only in
# `gui` mode, so the command line and the workers still run headless.
add_library(StressorUI STATIC)

if (TARGET eacp-ui AND TARGET eacp-gpu)
    target_sources(StressorUI PRIVATE
            Source/UI/Gui-On.cpp
            Source/UI/MainWindow.cpp
            Source/UI/ProgressBar.cpp)

    # "Open plugin…": on macOS a panel that picks bundles (folders) as they
    # are; eacp's file chooser elsewhere.
    if (APPLE)
        target_sources(StressorUI PRIVATE Source/UI/PluginPicker-macOS.mm)
        target_link_libraries(StressorUI PRIVATE "-framework AppKit")
    else ()
        target_sources(StressorUI PRIVATE Source/UI/PluginPicker-Default.cpp)
    endif ()

    if (WIN32)
        target_sources(StressorUI PRIVATE Source/UI/GuiPlatform-Windows.cpp)
        makeasound_isolate_windows_sources(Source/UI/GuiPlatform-Windows.cpp)
    elseif (LINUX)
        target_sources(StressorUI PRIVATE Source/UI/GuiPlatform-Linux.cpp)
    else ()
        target_sources(StressorUI PRIVATE Source/UI/GuiPlatform-Default.cpp)
    endif ()

    target_link_libraries(StressorUI PUBLIC eacp-ui eacp-gpu)
else ()
    target_sources(StressorUI PRIVATE Source/UI/Gui-Off.cpp)
endif ()

target_include_directories(StressorUI PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)
# The window draws the core's GuiModel but links the core INTERFACE only, which
# would otherwise bring the validator's interposers into this archive.
target_link_libraries(StressorUI
        PUBLIC MakeASound::Core
        PRIVATE MakeASoundHosting
        INTERFACE StressorCore)
makeasound_library_settings(StressorUI)

add_executable(Stressor Main.cpp)
target_link_libraries(Stressor PRIVATE
        StressorCore StressorEditors StressorUI MakeASoundValidator)

# The vst3 validator worker (`--makeasound-vst3validator`), or the reason there
# is none.
if (TARGET StressorVST3Validator)
    target_sources(Stressor PRIVATE Source/VST3ValidatorWorker-On.cpp)
    target_link_libraries(Stressor PRIVATE StressorVST3Validator)
else ()
    target_sources(Stressor PRIVATE Source/VST3ValidatorWorker-Off.cpp)
endif ()

# Sealed as every host is, except for operator new and delete: a plugin's new is
# counted by "Allocations during process" only while this executable exports
# them (Validator/AllocationCheck.h).
makeasound_enable_hosting(Stressor EXPORT_ALLOCATORS)
set_makeasound_target_settings(Stressor)

# The release's identity, with one version, MakeASound's own (not the nearest
# project()'s, which a consumer's tree may set).
set(stressor_name Stressor)
set(stressor_identifier com.makeasound.stressor)
set(stressor_company "Eyal Amir")
set(stressor_version "${MakeASound_VERSION}")

# eacp_embed_app_info stamps it into the binary: the bundle's version keys on
# macOS, a VERSIONINFO resource on Windows, and the AppInfo that eacp's
# Platform::getAppVersion() reads everywhere.
set_target_properties(Stressor PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "${stressor_name}"
        EACP_COMPANY_NAME "${stressor_company}"
        EACP_APP_VERSION "${stressor_version}")
eacp_embed_app_info(Stressor)

# The same identity for deploy tools (EDeploy), written at configure time beside
# the build's Tools/Stressor so they read the version without running the binary
# or parsing a plist. Its path and keys are a contract: add keys, never rename
# one.
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/StressorRelease.json" @ONLY
        CONTENT [==[
{
    "name": "@stressor_name@",
    "identifier": "@stressor_identifier@",
    "version": "@stressor_version@",
    "company": "@stressor_company@"
}
]==])

# An app bundle with LSUIElement, or the process and every worker would flash a
# Dock tile before main() could hide it. Signed ad hoc after every link; a plist
# change relinks, and so re-signs.
if (APPLE)
    set_target_properties(Stressor PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_GUI_IDENTIFIER "${stressor_identifier}")
    eacp_add_plist_entries(Stressor LSUIElement TRUE)
    set_property(TARGET Stressor APPEND PROPERTY LINK_DEPENDS
            "$<TARGET_BUNDLE_CONTENT_DIR:Stressor>/Info.plist")
    add_custom_command(TARGET Stressor POST_BUILD
            COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:Stressor>"
            VERBATIM)
endif ()
