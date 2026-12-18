# makeasound_add_plugin's Windows VERSIONINFO, checked at the CMake level:
#
#   fields, tooMany, noNumber, overflow, rcString, rc
#                     the helpers in script mode, on every platform
#                     (Resource.cmake); tooMany, noNumber and overflow expect
#                     their WARNING and no error
#   compileRc         on Windows with an llvm-rc found, the .rc compiled by it
#   built*            also prove the .rc through the build's own RC compiler;
#                     configure with -DCMAKE_RC_COMPILER=<llvm-rc> to prove it
#                     through CMake's llvm-rc rule
#   built<FORMAT>     on Windows, the VersionInfo Windows reads from each binary
#                     VersionInfoFixture built (CheckVersionInfo.ps1): a two-number
#                     VERSION with a suffix, and a COMPANY with quotes, a
#                     backslash and non-ASCII letters
#   builtFourVST3     the same for VersionInfoFour's VST3: a four-number VERSION
#                     with a leading v, and a COMPANY with CJK and a character
#                     past U+FFFF (a surrogate pair)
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

find_program(MAKEASOUND_POWERSHELL NAMES pwsh powershell REQUIRED)
set(version_info_targets "")

# CMake/VersionInfo/<TEST>: <plugin>-<format>'s VersionInfo is NAME, COMPANY and
# VERSION, its numeric version NUMBERS (four, comma-separated).
function(version_info_test test plugin format name company version numbers)
    set(target ${plugin}-${format})

    if (NOT TARGET ${target})
        return()
    endif ()

    set(version_info_targets ${version_info_targets} ${target} PARENT_SCOPE)
    get_target_property(suffix ${target} SUFFIX)
    string(REPLACE "," ";" numbers "${numbers}")
    list(GET numbers 0 major)
    list(GET numbers 1 minor)
    list(GET numbers 2 build)
    list(GET numbers 3 private)

    set(expected "${CMAKE_CURRENT_BINARY_DIR}/${target}-expected.txt")
    file(CONFIGURE OUTPUT "${expected}" @ONLY CONTENT [==[
FileVersion=@version@
ProductVersion=@version@
FileMajorPart=@major@
FileMinorPart=@minor@
FileBuildPart=@build@
FilePrivatePart=@private@
ProductMajorPart=@major@
ProductMinorPart=@minor@
ProductBuildPart=@build@
ProductPrivatePart=@private@
ProductName=@name@
FileDescription=@name@
InternalName=@name@
OriginalFilename=@name@@suffix@
CompanyName=@company@
]==])

    add_test(NAME CMake/VersionInfo/${test}
            COMMAND "${MAKEASOUND_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass
                    -File "${CMAKE_CURRENT_SOURCE_DIR}/CheckVersionInfo.ps1"
                    -Binary "$<TARGET_FILE:${target}>"
                    -Expected "${expected}")
endfunction()

foreach (format IN ITEMS VST3 AAX CLAP)
    version_info_test(built${format} VersionInfoFixture ${format}
            "VersionInfo Fixture" "Ünïcødé \"Quoted\" Back\\slash Co" "2.5-beta1"
            "2,5,0,0")
endforeach ()

version_info_test(builtFourVST3 VersionInfoFour VST3
        "VersionInfo Four" "Beat 🎵 日本 Co" "v1.2.3.4" "1,2,3,4")

# The binaries must exist before the tests read them, so they build with the
# suite, as the bundle-id fixtures do.
if (version_info_targets)
    add_custom_target(VersionInfoFixtures DEPENDS ${version_info_targets})
    set_target_properties(VersionInfoFixtures PROPERTIES FOLDER Tests/VersionInfo)
    set(MAKEASOUND_VERSION_INFO_FIXTURES VersionInfoFixtures PARENT_SCOPE)
endif ()
