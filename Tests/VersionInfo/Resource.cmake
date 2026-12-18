# cmake -D PLUGIN_CMAKE=<CMake/MakeASoundPlugin.cmake> -D CASE=<case>
#       [-D LLVM_RC=<llvm-rc>] -P Resource.cmake
#
# The Windows VERSIONINFO makeasound_add_plugin gives each plug-in binary, as its
# helpers make it, with no target made:
#
#   fields     VERSION's numbers as FILEVERSION's four: 1 to 4 of them, padded
#              with 0, a leading v or V and a suffix ignored, leading zeros
#              dropped
#   tooMany    five numbers: the first four, and a WARNING the test expects
#   noNumber   no leading number: 0,0,0,0 and a WARNING
#   overflow   a number over 65535 (a date): 0,0,0,0 and a WARNING
#   rcString   strings as wide rc literals in ASCII: quotes and backslashes
#              doubled, line breaks and tabs made spaces, non-ASCII as \xHHHH
#              UTF-16 units (a surrogate pair past U+FFFF)
#   cppLiteral strings as C++ wide literals in ASCII (CppLiteral.cmake): quotes
#              and backslashes escaped, control characters and non-ASCII as
#              \uXXXX, past U+FFFF \UXXXXXXXX
#   rc         the .rc written: its numeric versions and its escaped strings
#   compileRc  that .rc, from non-ASCII strings, compiled by LLVM_RC (which
#              rejects a non-ASCII byte unless told its code page)
include("${PLUGIN_CMAKE}")
include("${CMAKE_CURRENT_LIST_DIR}/CppLiteral.cmake")

function(expect actual expected)
    if (NOT "${actual}" STREQUAL "${expected}")
        message(SEND_ERROR "got '${actual}', expected '${expected}'")
    endif ()
endfunction()

function(expect_fields version expected)
    _makeasound_windows_version_fields("${version}" fields)
    expect("${fields}" "${expected}")
endfunction()

function(write_test_rc path)
    _makeasound_write_version_rc("${path}"
            VERSION "2.5-beta1"
            COMPANY "Ünïcødé \"Quoted\" Back\\slash;Co\nLtd\tInc"
            NAME "My Plug-in"
            FILENAME "My Plug-in.vst3")
endfunction()

if (CASE STREQUAL "fields")
    expect_fields("7" "7,0,0,0")
    expect_fields("1.2" "1,2,0,0")
    expect_fields("1.2.3" "1,2,3,0")
    expect_fields("1.2.3.4" "1,2,3,4")
    expect_fields("v1.2.3" "1,2,3,0")
    expect_fields("V2.0.1.9" "2,0,1,9")
    expect_fields("2.5-beta1" "2,5,0,0")
    expect_fields("1.0.0 (build 7)" "1,0,0,0")
    expect_fields("1.2.x" "1,2,0,0")
    expect_fields("01.010.0.00" "1,10,0,0")
    expect_fields("65535.0.0.65535" "65535,0,0,65535")
elseif (CASE STREQUAL "tooMany")
    expect_fields("1.2.3.4.5" "1,2,3,4")
elseif (CASE STREQUAL "noNumber")
    expect_fields("dev" "0,0,0,0")
    expect_fields("v" "0,0,0,0")
elseif (CASE STREQUAL "overflow")
    expect_fields("20261218" "0,0,0,0")
    expect_fields("1.65536" "0,0,0,0")
elseif (CASE STREQUAL "rcString")
    function(expect_rc_string value expected)
        _makeasound_rc_string("${value}" escaped)
        expect("${escaped}" "${expected}")
    endfunction()

    expect_rc_string("Plain Name 1.0" "Plain Name 1.0")
    expect_rc_string("Say \"hi\"" "Say \"\"hi\"\"")
    expect_rc_string("C:\\Back\\slash" "C:\\\\Back\\\\slash")
    expect_rc_string("Semi;colon" "Semi;colon")
    expect_rc_string("Line\nbreak\r\nand\ttab" "Line break  and tab")
    # 2-, 3- and 4-byte UTF-8; a hex digit after an escape stays a character.
    expect_rc_string("Ünïcødé" "\\x00DCn\\x00EFc\\x00F8d\\x00E9")
    expect_rc_string("€uro" "\\x20ACuro")
    expect_rc_string("日本" "\\x65E5\\x672C")
    expect_rc_string("Beat 🎵A" "Beat \\xD83C\\xDFB5A")
elseif (CASE STREQUAL "cppLiteral")
    function(expect_literal value expected)
        _makeasound_cpp_wide_literal("${value}" literal)
        expect("${literal}" "${expected}")
    endfunction()

    expect_literal("" "L\"\"")
    expect_literal("Plain Name 1.0" "L\"Plain Name 1.0\"")
    expect_literal("Say \"hi\"" "L\"Say \\\"hi\\\"\"")
    expect_literal("C:\\Back\\slash" "L\"C:\\\\Back\\\\slash\"")
    expect_literal("Semi;colon" "L\"Semi;colon\"")
    expect_literal("Line\nbreak\tand tab" "L\"Line\\u000Abreak\\u0009and tab\"")
    # 2-, 3- and 4-byte UTF-8; a hex digit after an escape stays a character.
    expect_literal("Ünïcødé" "L\"\\u00DCn\\u00EFc\\u00F8d\\u00E9\"")
    expect_literal("€uro" "L\"\\u20ACuro\"")
    expect_literal("日本" "L\"\\u65E5\\u672C\"")
    expect_literal("Beat 🎵A" "L\"Beat \\U0001F3B5A\"")
elseif (CASE STREQUAL "rc")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/VersionInfoTest-version.rc")
    write_test_rc("${rc}")
    file(READ "${rc}" content)
    file(REMOVE "${rc}")

    string(HEX "${content}" hex)

    if (hex MATCHES "^(..)*[89a-f].")
        message(SEND_ERROR "the .rc is not all ASCII:\n${content}")
    endif ()

    foreach (line IN ITEMS
            "FILEVERSION 2,5,0,0"
            "PRODUCTVERSION 2,5,0,0"
            "FILETYPE 0x2L"
            "VALUE \"CompanyName\", L\"\\x00DCn\\x00EFc\\x00F8d\\x00E9 \"\"Quoted\"\" Back\\\\slash;Co Ltd Inc\""
            "VALUE \"FileDescription\", L\"My Plug-in\""
            "VALUE \"FileVersion\", L\"2.5-beta1\""
            "VALUE \"InternalName\", L\"My Plug-in\""
            "VALUE \"OriginalFilename\", L\"My Plug-in.vst3\""
            "VALUE \"ProductName\", L\"My Plug-in\""
            "VALUE \"ProductVersion\", L\"2.5-beta1\"")
        string(FIND "${content}" "${line}" at)

        if (at EQUAL -1)
            message(SEND_ERROR "the .rc lacks '${line}':\n${content}")
        endif ()
    endforeach ()
elseif (CASE STREQUAL "compileRc")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/VersionInfoCompile-version.rc")
    set(res "${CMAKE_CURRENT_BINARY_DIR}/VersionInfoCompile-version.res")
    write_test_rc("${rc}")

    execute_process(COMMAND "${LLVM_RC}" -no-preprocess /fo "${res}" "${rc}"
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output)
    file(REMOVE "${rc}" "${res}")

    if (NOT result EQUAL 0)
        message(SEND_ERROR "${LLVM_RC} failed (${result}):\n${output}")
    endif ()
else ()
    message(FATAL_ERROR "unknown CASE '${CASE}'")
endif ()
