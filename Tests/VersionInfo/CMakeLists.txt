# makeasound_add_plugin's Windows VERSIONINFO, checked at the CMake level:
#
#   fields, noNumber, tooMany, overflow, rc
#                     the helpers in script mode, on every platform
#                     (Resource.cmake)
#   built<FORMAT>     on Windows, the VersionInfo Windows reads from each binary
#                     VersionInfoFixture built (CheckVersionInfo.ps1): a two-number
#                     VERSION with a suffix, and a COMPANY with quotes, a
#                     backslash and non-ASCII letters
_makeasound_cmake_script_test(VersionInfo/fields fields Resource.cmake)
_makeasound_cmake_script_test(VersionInfo/noNumber noNumber Resource.cmake
        EXPECT_ERROR "does[ \n]+not[ \n]+begin[ \n]+with[ \n]+a[ \n]+number")
_makeasound_cmake_script_test(VersionInfo/tooMany tooMany Resource.cmake
        EXPECT_ERROR "more[ \n]+than[ \n]+the[ \n]+4[ \n]+numbers")
_makeasound_cmake_script_test(VersionInfo/overflow overflow Resource.cmake
        EXPECT_ERROR "65536[ \n]+is[ \n]+over[ \n]+65535")
_makeasound_cmake_script_test(VersionInfo/rc rc Resource.cmake)

if (NOT WIN32)
    return()
endif ()

set(version_info_name "VersionInfo Fixture")
set(version_info_company "Ünïcødé \"Quoted\" Back\\slash Co")
set(version_info_version "2.5-beta1")

makeasound_add_plugin(VersionInfoFixture
        FORMATS VST3 AAX CLAP
        OUTPUT_NAME "${version_info_name}"
        COMPANY "${version_info_company}"
        VERSION "${version_info_version}"
        BUNDLE_DIRECTORY "${CMAKE_BINARY_DIR}/VersionInfoFixtures"
        NO_INSTALL
        FOLDER Tests/VersionInfo
        SOURCES Fixture.cpp)

find_program(MAKEASOUND_POWERSHELL NAMES pwsh powershell REQUIRED)
set(version_info_targets "")

foreach (format IN ITEMS VST3 AAX CLAP)
    set(target VersionInfoFixture-${format})

    if (NOT TARGET ${target})
        continue()
    endif ()

    list(APPEND version_info_targets ${target})
    get_target_property(suffix ${target} SUFFIX)

    set(expected "${CMAKE_CURRENT_BINARY_DIR}/${target}-expected.txt")
    file(CONFIGURE OUTPUT "${expected}" @ONLY CONTENT [==[
FileVersion=@version_info_version@
ProductVersion=@version_info_version@
FileMajorPart=2
FileMinorPart=5
FileBuildPart=0
FilePrivatePart=0
ProductMajorPart=2
ProductMinorPart=5
ProductName=@version_info_name@
FileDescription=@version_info_name@
InternalName=@version_info_name@
OriginalFilename=@version_info_name@@suffix@
CompanyName=@version_info_company@
]==])

    add_test(NAME CMake/VersionInfo/built${format}
            COMMAND "${MAKEASOUND_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass
                    -File "${CMAKE_CURRENT_SOURCE_DIR}/CheckVersionInfo.ps1"
                    -Binary "$<TARGET_FILE:${target}>"
                    -Expected "${expected}")
endforeach ()

# The binaries must exist before the tests read them, so they build with the
# suite, as the bundle-id fixtures do.
if (version_info_targets)
    add_custom_target(VersionInfoFixtures DEPENDS ${version_info_targets})
    set_target_properties(VersionInfoFixtures PROPERTIES FOLDER Tests/VersionInfo)
    set(MAKEASOUND_VERSION_INFO_FIXTURES VersionInfoFixtures PARENT_SCOPE)
endif ()
