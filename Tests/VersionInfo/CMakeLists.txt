# makeasound_add_plugin's Windows VERSIONINFO, checked at the CMake level:
#
#   fields, tooMany, noNumber, overflow, rcString, rc
#                     the helpers in script mode, on every platform
#                     (Resource.cmake); tooMany, noNumber and overflow expect
#                     their WARNING and no error
#   compileRc         on Windows with an llvm-rc found, the .rc compiled by it
#
# and on Windows the fixtures whose binaries MakeASoundTests reads back through
# the Win32 version API (Tests/VersionInfoTests-Windows.cpp, which holds the
# identities declared here, so keep the two in step), proving the .rc through
# the build's own RC compiler; configure with -DCMAKE_RC_COMPILER=<llvm-rc> to
# prove it through CMake's llvm-rc rule:
#
#   VersionInfoFixture  VST3, AAX and CLAP: a two-number VERSION with a suffix,
#                       and a COMPANY with quotes, a backslash and non-ASCII
#                       letters
#   VersionInfoFour     VST3: a four-number VERSION with a leading v, and a
#                       COMPANY with CJK and a character past U+FFFF (a
#                       surrogate pair)
_makeasound_cmake_script_test(VersionInfo/fields fields Resource.cmake)
_makeasound_cmake_script_test(VersionInfo/rcString rcString Resource.cmake)
_makeasound_cmake_script_test(VersionInfo/rc rc Resource.cmake)

foreach (case IN ITEMS tooMany noNumber overflow)
    _makeasound_cmake_script_test(VersionInfo/${case} ${case} Resource.cmake)
    set_tests_properties(CMake/VersionInfo/${case} PROPERTIES
            PASS_REGULAR_EXPRESSION "CMake Warning"
            FAIL_REGULAR_EXPRESSION "CMake Error")
endforeach ()

if (NOT WIN32)
    return()
endif ()

get_filename_component(cxx_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
find_program(MAKEASOUND_LLVM_RC NAMES llvm-rc HINTS "${cxx_compiler_dir}")

if (MAKEASOUND_LLVM_RC)
    add_test(NAME CMake/VersionInfo/compileRc
            COMMAND ${CMAKE_COMMAND}
                    -D "PLUGIN_CMAKE=${PROJECT_SOURCE_DIR}/CMake/MakeASoundPlugin.cmake"
                    -D CASE=compileRc -D "LLVM_RC=${MAKEASOUND_LLVM_RC}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/Resource.cmake")
endif ()

set(version_info_dir "${CMAKE_BINARY_DIR}/VersionInfoFixtures")

makeasound_add_plugin(VersionInfoFixture
        FORMATS VST3 AAX CLAP
        OUTPUT_NAME "VersionInfo Fixture"
        COMPANY "Ünïcødé \"Quoted\" Back\\slash Co"
        VERSION "2.5-beta1"
        BUNDLE_DIRECTORY "${version_info_dir}"
        NO_INSTALL
        FOLDER Tests/VersionInfo
        SOURCES Fixture.cpp)

makeasound_add_plugin(VersionInfoFour
        FORMATS VST3
        OUTPUT_NAME "VersionInfo Four"
        COMPANY "Beat 🎵 日本 Co"
        VERSION "v1.2.3.4"
        BUNDLE_DIRECTORY "${version_info_dir}"
        NO_INSTALL
        FOLDER Tests/VersionInfo
        SOURCES Fixture.cpp)

# MAKEASOUND_VERSION_INFO_<NAME>: each binary's path, for the test source, empty
# for a format that was not built.
set(version_info_targets "")
set(version_info_definitions "")

foreach (binary IN ITEMS VST3:VersionInfoFixture-VST3 AAX:VersionInfoFixture-AAX
        CLAP:VersionInfoFixture-CLAP FOUR:VersionInfoFour-VST3)
    string(REPLACE ":" ";" binary "${binary}")
    list(GET binary 0 key)
    list(GET binary 1 target)
    set(path "")

    if (TARGET ${target})
        list(APPEND version_info_targets ${target})
        set(path "$<TARGET_FILE:${target}>")
    endif ()

    list(APPEND version_info_definitions "MAKEASOUND_VERSION_INFO_${key}=\"${path}\"")
endforeach ()

# The binaries must exist before the tests read them, so they build with the
# suite, as the bundle-id fixtures do.
if (version_info_targets)
    add_custom_target(VersionInfoFixtures DEPENDS ${version_info_targets})
    set_target_properties(VersionInfoFixtures PROPERTIES FOLDER Tests/VersionInfo)
    set(MAKEASOUND_VERSION_INFO_FIXTURES VersionInfoFixtures PARENT_SCOPE)
    set(MAKEASOUND_VERSION_INFO_DEFINITIONS "${version_info_definitions}"
            PARENT_SCOPE)
endif ()
