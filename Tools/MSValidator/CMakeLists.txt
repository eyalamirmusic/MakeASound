# MSValidator: validates plugins with MakeASoundValidator's tests, each test (or
# each plugin) in a worker process, which is this binary relaunched. One binary
# is the command line, its own validation and scan workers, and later the eacp
# GUI (plan.md, phase 4).
#
#   MSValidatorCore   the scheduler, the worker protocol, the command line and
#                     the external validators (auval, aaxval, Steinberg's VST 3
#                     validator), for Main.cpp now and the GUI later
#   MSValidatorEditors the editor tests' windows, the one part with graphics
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
        Source/Discovery.cpp
        Source/External.cpp
        Source/Scheduler.cpp
        Source/ToolOptions.cpp
        Source/WorkerProtocol.cpp)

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

add_executable(MSValidator Main.cpp)
target_link_libraries(MSValidator PRIVATE
        MSValidatorCore MSValidatorEditors MakeASoundValidator)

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
