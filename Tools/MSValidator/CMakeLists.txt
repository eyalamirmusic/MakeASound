# MSValidator: validates plugins with MakeASoundValidator's tests, each test (or
# each plugin) in a worker process, which is this binary relaunched. One binary
# is the command line, its own validation and scan workers, and the eacp GUI
# (`MSValidator gui`; plan.md, phase 4).
#
#   MSValidatorCore   the session (one run, from options to reports), the
#                     scheduler, the worker protocol, the command line, the
#                     external validators (auval, aaxval, Steinberg's VST 3
#                     validator) and the GUI's graphics-free model (GuiModel),
#                     for Main.cpp and the window
#   MSValidatorEditors the editor tests' windows, with eacp graphics
#   MSValidatorUI     the window of `MSValidator gui`, the one part with eacp's UI
#   MSValidator       the executable: Main.cpp over the core
#   vst3validator     Steinberg's validator, built beside it (VST3Validator.cmake)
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

add_library(MSValidatorCore STATIC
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
    target_sources(MSValidatorCore PRIVATE Source/CommandLineQuoting-Windows.cpp)
else ()
    target_sources(MSValidatorCore PRIVATE Source/CommandLineQuoting-Default.cpp)
endif ()

# auval exists only on macOS.
if (APPLE)
    target_sources(MSValidatorCore PRIVATE Source/External-macOS.cpp)
else ()
    target_sources(MSValidatorCore PRIVATE Source/External-Default.cpp)
endif ()

# aaxval runs through MakeASoundPluginval's driver, where that library is built.
if (TARGET MakeASoundPluginval)
    target_sources(MSValidatorCore PRIVATE Source/AAXWorker-On.cpp)
    target_link_libraries(MSValidatorCore PRIVATE MakeASoundPluginval)
else ()
    target_sources(MSValidatorCore PRIVATE Source/AAXWorker-Off.cpp)
endif ()

# Steinberg's VST 3 validator, an executable of its own built beside MSValidator
# (VST3Validator.cmake), which finds it by this name; with no name, the "vst3
# validator" job is skipped.
if (TARGET vst3sdk-hosting)
    include(${CMAKE_CURRENT_SOURCE_DIR}/VST3Validator.cmake)
    set(msvalidator_vst3_validator "$<TARGET_FILE_NAME:vst3validator>")
else ()
    set(msvalidator_vst3_validator "")
endif ()

target_compile_definitions(MSValidatorCore PRIVATE
        "MSVALIDATOR_VST3_VALIDATOR_NAME=\"${msvalidator_vst3_validator}\"")

target_include_directories(MSValidatorCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(MSValidatorCore
        PUBLIC MakeASoundHosting MakeASoundScanProtocol eacp-core
        INTERFACE MakeASoundValidator)
set_makeasound_target_settings(MSValidatorCore)

# The --help text is data, not code: embedded so the binary carries it with no
# file to ship. The ResEmbed runtime key is the file's basename, so the files
# must keep their names.
res_embed_add(MSValidatorCore
        FILES     Resources/Description.txt
                  Resources/Epilogue.txt
        NAMESPACE MSValidatorHelp
        CATEGORY  MSValidatorHelp)

# MSValidatorEditors: the editor tests' windows (EditorWindows.h), apart from the
# core so only what shows editors links graphics: MakeASoundHostedEditor's
# editors in eacp windows, where the hosted editors are built, and otherwise
# only the reason there are none. Like the core, it links the validator
# INTERFACE only.
add_library(MSValidatorEditors STATIC)

if (TARGET MakeASoundHostedEditor)
    target_sources(MSValidatorEditors PRIVATE Source/EditorWindows-On.cpp)

    if (WIN32)
        target_sources(MSValidatorEditors PRIVATE
                Source/EditorWindowsPlatform-Windows.cpp)

        # Out of unity: windows.h defines min, max, near and far for every file
        # after it in a batch.
        set_source_files_properties(Source/EditorWindowsPlatform-Windows.cpp
                PROPERTIES
                SKIP_UNITY_BUILD_INCLUSION ON
                COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
    elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(MSValidatorEditors PRIVATE
                Source/EditorWindowsPlatform-Linux.cpp)
    else ()
        target_sources(MSValidatorEditors PRIVATE
                Source/EditorWindowsPlatform-Default.cpp)
    endif ()

    target_link_libraries(MSValidatorEditors PRIVATE
            MakeASoundHostedEditor eacp-graphics)
else ()
    target_sources(MSValidatorEditors PRIVATE Source/EditorWindows-Off.cpp)
endif ()

target_include_directories(MSValidatorEditors PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(MSValidatorEditors
        PUBLIC MakeASoundHosting eacp-core
        INTERFACE MakeASoundValidator)
set_makeasound_target_settings(MSValidatorEditors)

# `MSValidator gui [<plugin>]` (Source/GuiCommand.h): recognised in the core,
# graphics-free, so the tests read it without a display.
target_sources(MSValidatorCore PRIVATE Source/GuiCommand.cpp)

# MSValidatorUI: the window (Source/UI/), the one target of the tool linking
# eacp's UI, so MSValidatorCore and MakeASoundValidator stay graphics-free.
# Where eacp's UI is not built, only the reason there is no window. Its
# platform half (GuiPlatform.h) frees a console made for it on Windows and
# checks for a display on Linux. Linking it creates nothing: a window exists
# only in `gui` mode, so the command line and the workers still run headless.
add_library(MSValidatorUI STATIC)

if (TARGET eacp-ui AND TARGET eacp-gpu)
    target_sources(MSValidatorUI PRIVATE
            Source/UI/Gui-On.cpp
            Source/UI/MainWindow.cpp
            Source/UI/ProgressBar.cpp)

    # "Open plugin…": on macOS a panel that picks bundles (folders) as they
    # are; eacp's file chooser elsewhere.
    if (APPLE)
        target_sources(MSValidatorUI PRIVATE Source/UI/PluginPicker-macOS.mm)
        target_link_libraries(MSValidatorUI PRIVATE "-framework AppKit")
    else ()
        target_sources(MSValidatorUI PRIVATE Source/UI/PluginPicker-Default.cpp)
    endif ()

    if (WIN32)
        target_sources(MSValidatorUI PRIVATE Source/UI/GuiPlatform-Windows.cpp)

        # Out of unity, as EditorWindowsPlatform-Windows.cpp is.
        set_source_files_properties(Source/UI/GuiPlatform-Windows.cpp
                PROPERTIES
                SKIP_UNITY_BUILD_INCLUSION ON
                COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
    elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(MSValidatorUI PRIVATE Source/UI/GuiPlatform-Linux.cpp)
    else ()
        target_sources(MSValidatorUI PRIVATE Source/UI/GuiPlatform-Default.cpp)
    endif ()

    target_link_libraries(MSValidatorUI PUBLIC eacp-ui eacp-gpu)
else ()
    target_sources(MSValidatorUI PRIVATE Source/UI/Gui-Off.cpp)
endif ()

target_include_directories(MSValidatorUI PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)
# The window draws the core's GuiModel (Session, TargetScanner), but links the
# core INTERFACE only, as MSValidatorEditors links the validator: linked PUBLIC
# or PRIVATE, the core would bring MakeASoundValidator's INTERFACE sources (the
# allocation interposers) into this archive. The executable links the core and
# the validator itself, so the interposers compile there alone. The headers it
# includes need only the include root and the hosting library's, which carries
# no INTERFACE sources.
target_link_libraries(MSValidatorUI
        PUBLIC MakeASound::Core eacp-core
        PRIVATE MakeASoundHosting
        INTERFACE MSValidatorCore)
set_makeasound_target_settings(MSValidatorUI)

add_executable(MSValidator Main.cpp)
target_link_libraries(MSValidator PRIVATE
        MSValidatorCore MSValidatorEditors MSValidatorUI MakeASoundValidator)

# Built with it, into the same folder, where MSValidator looks for it.
if (TARGET vst3validator)
    add_dependencies(MSValidator vst3validator)
    set_target_properties(vst3validator PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:MSValidator>")
endif ()

# Sealed as every host is, except for operator new and delete: a plugin's new is
# counted by "Allocations during process" only while this executable exports
# them (Validator/AllocationCheck.h).
makeasound_enable_hosting(MSValidator EXPORT_ALLOCATORS)
set_makeasound_target_settings(MSValidator)

# A bare executable has no bundle for AppKit to read LSUIElement from, so the
# process, and every worker, would flash a Dock tile before main() could hide it.
# macOS reads an Info.plist embedded in __TEXT,__info_plist as the dictionary.
if (APPLE)
    set(msvalidator_info_plist "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")

    target_link_options(MSValidator PRIVATE
            "LINKER:-sectcreate,__TEXT,__info_plist,${msvalidator_info_plist}")
    set_property(TARGET MSValidator APPEND PROPERTY
            LINK_DEPENDS "${msvalidator_info_plist}")
endif ()
