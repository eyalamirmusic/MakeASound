# cmake -D PLUGIN_CMAKE=<CMake/MakeASoundPlugin.cmake> -D CASE=<case> -P Resource.cmake
#
# The Windows VERSIONINFO makeasound_add_plugin gives each plug-in binary, as its
# helpers make it, with no target made:
#
#   fields    VERSION's numbers as FILEVERSION's four: 1 to 4 of them, padded
#             with 0, a suffix ignored, leading zeros dropped
#   noNumber  a VERSION that does not begin with a number: a FATAL_ERROR
#   tooMany   five numbers: a FATAL_ERROR
#   overflow  a number over 65535: a FATAL_ERROR
#   rc        the .rc written: its numeric versions, its strings escaped (quotes
#             and backslashes doubled, line breaks made spaces, UTF-8 kept)
include("${PLUGIN_CMAKE}")

function(expect actual expected)
    if (NOT "${actual}" STREQUAL "${expected}")
        message(SEND_ERROR "got '${actual}', expected '${expected}'")
    endif ()
endfunction()

function(expect_fields version expected)
    _makeasound_windows_version_fields("${version}" fields)
    expect("${fields}" "${expected}")
endfunction()

if (CASE STREQUAL "fields")
    expect_fields("7" "7,0,0,0")
    expect_fields("1.2" "1,2,0,0")
    expect_fields("1.2.3" "1,2,3,0")
    expect_fields("1.2.3.4" "1,2,3,4")
    expect_fields("2.5-beta1" "2,5,0,0")
    expect_fields("1.0.0 (build 7)" "1,0,0,0")
    expect_fields("1.2.x" "1,2,0,0")
    expect_fields("01.010.0.00" "1,10,0,0")
    expect_fields("65535.0.0.65535" "65535,0,0,65535")
elseif (CASE STREQUAL "noNumber")
    _makeasound_windows_version_fields("v1.2" fields)
elseif (CASE STREQUAL "tooMany")
    _makeasound_windows_version_fields("1.2.3.4.5" fields)
elseif (CASE STREQUAL "overflow")
    _makeasound_windows_version_fields("1.65536" fields)
elseif (CASE STREQUAL "rc")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/VersionInfoTest-version.rc")
    _makeasound_write_version_rc("${rc}"
            VERSION "2.5-beta1"
            COMPANY "Ünïcødé \"Quoted\" Back\\slash;Co\nLtd"
            NAME "My Plug-in"
            FILENAME "My Plug-in.vst3")
    file(READ "${rc}" content)
    file(REMOVE "${rc}")

    foreach (line IN ITEMS
            "#pragma code_page(65001)"
            "FILEVERSION 2,5,0,0"
            "PRODUCTVERSION 2,5,0,0"
            "FILETYPE 0x2L"
            "VALUE \"CompanyName\", \"Ünïcødé \"\"Quoted\"\" Back\\\\slash;Co Ltd\""
            "VALUE \"FileDescription\", \"My Plug-in\""
            "VALUE \"FileVersion\", \"2.5-beta1\""
            "VALUE \"InternalName\", \"My Plug-in\""
            "VALUE \"OriginalFilename\", \"My Plug-in.vst3\""
            "VALUE \"ProductName\", \"My Plug-in\""
            "VALUE \"ProductVersion\", \"2.5-beta1\"")
        string(FIND "${content}" "${line}" at)

        if (at EQUAL -1)
            message(SEND_ERROR "the .rc lacks '${line}':\n${content}")
        endif ()
    endforeach ()
else ()
    message(FATAL_ERROR "unknown CASE '${CASE}'")
endif ()
