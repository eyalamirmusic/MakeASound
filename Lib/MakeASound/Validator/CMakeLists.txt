set(CMAKE_FOLDER Lib/Validator)

# MakeASoundValidator: validating plugins through MakeASoundHosting, for
# Tools/Stressor and any other validation tool. A test runs as one job in this
# process (Runner), reporting a stream of events a worker process can serialise;
# reports are JSON and JUnit.
#
# The one library that links ScopedMemoryAllocations, for "Allocations during
# process". INTERFACE, so its interposers compile into the executable that links
# this library and never into this archive; the library's own sources only call
# its API, which an executable without live interposers (Windows, where
# SCOPED_ALLOCATIONS_TEST is forced off) still has, and allocationChecking()
# reports that at run time. An executable must not seal its exports
# (makeasound_enable_hosting's -no_exported_symbols on macOS) if a plugin's
# operator new is to be counted: see AllocationCheck.h.
find_package(eacp REQUIRED)
find_package(ScopedMemoryAllocations REQUIRED)

add_library(MakeASoundValidator STATIC
        AllocationCheck.cpp
        BusTests.cpp
        CoreTests.cpp
        EditorTests.cpp
        Editors.cpp
        Events.cpp
        Locale.cpp
        Options.cpp
        ParameterTests.cpp
        ProcessingTests.cpp
        Random.cpp
        Report.cpp
        Runner.cpp
        Signal.cpp
        Test.cpp
        TestContext.cpp
        TimedRounds.cpp)

add_library(MakeASound::Validator ALIAS MakeASoundValidator)

# "Editor DPI Awareness" exists on Windows alone, with the thread DPI calls it
# makes; out of unity there, since windows.h defines min, max, near and far for
# every file after it in a batch.
if (WIN32)
    target_sources(MakeASoundValidator PRIVATE
            Backtrace-Windows.cpp
            DpiAwareness-Windows.cpp)
    set_source_files_properties(DpiAwareness-Windows.cpp PROPERTIES
            SKIP_UNITY_BUILD_INCLUSION ON
            COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX")
else ()
    target_sources(MakeASoundValidator PRIVATE
            Backtrace-Default.cpp
            DpiAwareness-Default.cpp)
endif ()

if (APPLE)
    target_sources(MakeASoundValidator PRIVATE EventLoopPump-macOS.cpp)
else ()
    target_sources(MakeASoundValidator PRIVATE EventLoopPump-Default.cpp)
endif ()

target_link_libraries(MakeASoundValidator
        PUBLIC MakeASoundHosting
        PRIVATE eacp-core
        INTERFACE AllocationsChecker)

target_include_directories(MakeASoundValidator PRIVATE
        $<TARGET_PROPERTY:AllocationsChecker,INTERFACE_INCLUDE_DIRECTORIES>)

if (MAKEASOUND_UNITY_BUILD)
    set_target_properties(MakeASoundValidator PROPERTIES UNITY_BUILD ON)
endif ()

set_makeasound_target_settings(MakeASoundValidator)
