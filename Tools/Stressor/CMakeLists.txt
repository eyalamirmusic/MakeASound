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
# The core links MakeASoundValidator INTERFACE only: the library carries
# ScopedMemoryAllocations' interposers as INTERFACE sources, which belong in the
# executable alone, never compiled into this archive as well.
find_package(eacp REQUIRED)
find_package(ResEmbed REQUIRED)

# The scan worker protocol, which this tool's scan workers speak; Apps/ is not
# always configured.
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

# How an argument is quoted for a shell: CommandLineToArgvW's rules on Windows,
# POSIX sh's elsewhere.
if (WIN32)
    target_sources(StressorCore PRIVATE Source/CommandLineQuoting-Windows.cpp)
else ()
    target_sources(StressorCore PRIVATE Source/CommandLineQuoting-Default.cpp)
endif ()

if (WIN32)
    target_sources(StressorCore PRIVATE Source/TimerResolution-Windows.cpp)
    set_source_files_properties(Source/TimerResolution-Windows.cpp
            PROPERTIES
            SKIP_UNITY_BUILD_INCLUSION ON
            COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
    target_link_libraries(StressorCore PRIVATE winmm)
else ()
    target_sources(StressorCore PRIVATE Source/TimerResolution-Default.cpp)
endif ()

# auval exists only on macOS.
if (APPLE)
    target_sources(StressorCore PRIVATE Source/External-macOS.cpp)
else ()
    target_sources(StressorCore PRIVATE Source/External-Default.cpp)
endif ()

# Steinberg's VST 3 validator, an executable of its own built beside Stressor
# (VST3Validator.cmake) when asked for, which Stressor finds by this name; with
# no name, a run that asks for the "vst3 validator" job reports it skipped,
# saying the build has none.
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

# The --help text is data, not code: embedded so the binary carries it with no
# file to ship. The ResEmbed runtime key is the file's basename, so the files
# must keep their names.
res_embed_add(StressorCore
        FILES     Resources/Description.txt
                  Resources/Epilogue.txt
        NAMESPACE StressorHelp
        CATEGORY  StressorHelp)

# StressorEditors: the editor tests' windows (EditorWindows.h), apart from the
# core so only what shows editors links graphics: MakeASoundHostedEditor's
# editors in eacp windows, where the hosted editors are built, and otherwise
# only the reason there are none. Like the core, it links the validator
# INTERFACE only.
add_library(StressorEditors STATIC)

if (TARGET MakeASoundHostedEditor)
    target_sources(StressorEditors PRIVATE Source/EditorWindows-On.cpp)

    if (WIN32)
        target_sources(StressorEditors PRIVATE
                Source/EditorWindowsPlatform-Windows.cpp)

        # Out of unity: windows.h defines min, max, near and far for every file
        # after it in a batch.
        set_source_files_properties(Source/EditorWindowsPlatform-Windows.cpp
                PROPERTIES
                SKIP_UNITY_BUILD_INCLUSION ON
                COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
    elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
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

# StressorUI: the window (Source/UI/), the one target of the tool linking
# eacp's UI, so StressorCore and MakeASoundValidator stay graphics-free.
# Where eacp's UI is not built, only the reason there is no window. Its
# platform half (GuiPlatform.h) frees a console made for it on Windows and
# checks for a display on Linux. Linking it creates nothing: a window exists
# only in `gui` mode, so the command line and the workers still run headless.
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

        # Out of unity, as EditorWindowsPlatform-Windows.cpp is.
        set_source_files_properties(Source/UI/GuiPlatform-Windows.cpp
                PROPERTIES
                SKIP_UNITY_BUILD_INCLUSION ON
                COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
    elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(StressorUI PRIVATE Source/UI/GuiPlatform-Linux.cpp)
    else ()
        target_sources(StressorUI PRIVATE Source/UI/GuiPlatform-Default.cpp)
    endif ()

    target_link_libraries(StressorUI PUBLIC eacp-ui eacp-gpu)
else ()
    target_sources(StressorUI PRIVATE Source/UI/Gui-Off.cpp)
endif ()

target_include_directories(StressorUI PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)
# The window draws the core's GuiModel (Session, TargetScanner), but links the
# core INTERFACE only, as StressorEditors links the validator: linked PUBLIC
# or PRIVATE, the core would bring MakeASoundValidator's INTERFACE sources (the
# allocation interposers) into this archive. The executable links the core and
# the validator itself, so the interposers compile there alone. The headers it
# includes need only the include root and the hosting library's, which carries
# no INTERFACE sources.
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

# A bare executable has no bundle for AppKit to read LSUIElement from, so the
# process, and every worker, would flash a Dock tile before main() could hide it.
# macOS reads an Info.plist embedded in __TEXT,__info_plist as the dictionary.
if (APPLE)
    set(stressor_info_plist "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")

    target_link_options(Stressor PRIVATE
            "LINKER:-sectcreate,__TEXT,__info_plist,${stressor_info_plist}")
    set_property(TARGET Stressor APPEND PROPERTY
            LINK_DEPENDS "${stressor_info_plist}")
endif ()
