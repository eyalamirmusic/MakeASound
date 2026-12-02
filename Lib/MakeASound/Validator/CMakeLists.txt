set(CMAKE_FOLDER Lib/Validator)

# MakeASoundValidator: validating plugins through MakeASoundHosting, for
# Tools/Stressor and any other validation tool.
#
# The one library that links ScopedMemoryAllocations, for "Allocations during
# process". INTERFACE, so its interposers compile into the executable that links
# this library and never into this archive. An executable must not seal its
# exports if a plugin's operator new is to be counted: see AllocationCheck.h.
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

# "Editor DPI Awareness" exists on Windows alone.
if (WIN32)
    target_sources(MakeASoundValidator PRIVATE
            Backtrace-Windows.cpp
            DpiAwareness-Windows.cpp)
    makeasound_isolate_windows_sources(DpiAwareness-Windows.cpp)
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

makeasound_library_settings(MakeASoundValidator)
