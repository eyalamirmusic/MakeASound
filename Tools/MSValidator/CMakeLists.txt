# MSValidator: validates plugins with MakeASoundValidator's tests, each test (or
# each plugin) in a worker process, which is this binary relaunched. One binary
# is the command line, its own validation and scan workers, and later the eacp
# GUI (plan.md, "MSValidator", phase 4).
#
#   MSValidatorCore   the scheduler, the worker protocol, the command line and
#                     the external validators (auval, aaxval), for Main.cpp now
#                     and the GUI later
#   MSValidator       the executable: Main.cpp over the core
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

add_executable(MSValidator Main.cpp)
target_link_libraries(MSValidator PRIVATE MSValidatorCore MakeASoundValidator)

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
