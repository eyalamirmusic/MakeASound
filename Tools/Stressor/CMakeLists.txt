# Stressor: validates plugins with MakeASoundValidator's tests, each test (or
# each plugin) in a worker process, which is this binary relaunched. One binary
# is the command line, its own validation and scan workers, and the eacp GUI
# (`Stressor gui`; plan.md, phase 4).
#
#   StressorCore   the session (one run, from options to reports), the
#                     scheduler, the worker protocol, the command line, the
#                     external validators (auval, Steinberg's VST 3
#                     validator) and the GUI's graphics-free model
#                     (GuiModel), for Main.cpp and the window
#   StressorEditors the editor tests' windows, with eacp graphics
#   StressorUI     the window of `Stressor gui`, the one part with eacp's UI
#   Stressor       the executable: Main.cpp over the core
#   vst3validator  Steinberg's validator, built beside it (VST3Validator.cmake)
#                     with MAKEASOUND_BUILD_VST3_VALIDATOR only
#
# The libraries link MakeASoundValidator INTERFACE only: it carries
# ScopedMemoryAllocations' interposers as INTERFACE sources, which belong in the
# executable alone.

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
        Source/Scheduler.cpp
        Source/Session.cpp
        Source/ToolOptions.cpp
        Source/WorkerProtocol.cpp)

# Shell quoting (CommandLineToArgvW's rules or POSIX sh's), and the timer
# resolution.
if (WIN32)
    target_sources(StressorCore PRIVATE
            Source/CommandLineQuoting-Windows.cpp
            Source/TimerResolution-Windows.cpp)
    makeasound_isolate_windows_sources(Source/TimerResolution-Windows.cpp)
    target_link_libraries(StressorCore PRIVATE winmm)
else ()
    target_sources(StressorCore PRIVATE
            Source/CommandLineQuoting-Default.cpp
            Source/TimerResolution-Default.cpp)
endif ()

# auval exists only on macOS.
if (APPLE)
    target_sources(StressorCore PRIVATE Source/External-macOS.cpp)
else ()
    target_sources(StressorCore PRIVATE Source/External-Default.cpp)
endif ()

# Stressor finds Steinberg's validator beside itself by this name; with none, a
# run that asks for the "vst3 validator" job reports it skipped.
if (MAKEASOUND_BUILD_VST3_VALIDATOR AND TARGET vst3sdk-hosting)
    include(${CMAKE_CURRENT_SOURCE_DIR}/VST3Validator.cmake)
    set(stressor_vst3_validator "$<TARGET_FILE_NAME:vst3validator>")
else ()
    set(stressor_vst3_validator "")
endif ()

target_compile_definitions(StressorCore PRIVATE
        "STRESSOR_VST3_VALIDATOR_NAME=\"${stressor_vst3_validator}\"")

target_include_directories(StressorCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(StressorCore
        PUBLIC MakeASoundHosting MakeASoundScanProtocol eacp-core
        INTERFACE MakeASoundValidator)
set_makeasound_target_settings(StressorCore)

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
        PUBLIC MakeASoundHosting eacp-core
        INTERFACE MakeASoundValidator)
set_makeasound_target_settings(StressorEditors)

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
        PUBLIC MakeASound::Core eacp-core
        PRIVATE MakeASoundHosting
        INTERFACE StressorCore)
set_makeasound_target_settings(StressorUI)

add_executable(Stressor Main.cpp)
target_link_libraries(Stressor PRIVATE
        StressorCore StressorEditors StressorUI MakeASoundValidator)

# Built with it, into the same folder, where Stressor looks for it.
if (TARGET vst3validator)
    add_dependencies(Stressor vst3validator)
    set_target_properties(vst3validator PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:Stressor>")
endif ()

# Sealed as every host is, except for operator new and delete: a plugin's new is
# counted by "Allocations during process" only while this executable exports
# them (Validator/AllocationCheck.h).
makeasound_enable_hosting(Stressor EXPORT_ALLOCATORS)
set_makeasound_target_settings(Stressor)

# LSUIElement, or the process and every worker would flash a Dock tile before
# main() could hide it.
if (APPLE)
    makeasound_embed_info_plist(Stressor "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")
endif ()
