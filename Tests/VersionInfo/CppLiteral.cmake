# _makeasound_cpp_wide_literal(<value> <out_var>)
#
# VALUE, UTF-8, as a C++ wide string literal, L"...", in ASCII alone: a quote and
# a backslash escaped, printable ASCII kept, and every other character (a control
# character, or anything past ASCII) a universal character name, \uXXXX, or
# \UXXXXXXXX past U+FFFF. Fixed width, so a hex digit after one is never read
# into it; the code points come from _makeasound_utf8_code_points (so
# MakeASoundPlugin.cmake must be included first), which never yields a
# surrogate, which a universal character name may not name. How the version
# tests write the identities they give their fixtures into the header the C++
# side checks them against (Tests/VersionInfo/CMakeLists.txt).
function(_makeasound_cpp_wide_literal value out_var)
    _makeasound_utf8_code_points("${value}" codes)
    set(result "L\"")

    foreach (code IN LISTS codes)
        if (code EQUAL 34)
            string(APPEND result "\\\"")
        elseif (code EQUAL 92)
            string(APPEND result "\\\\")
        elseif (code GREATER_EQUAL 32 AND code LESS 127)
            string(ASCII ${code} char)
            string(APPEND result "${char}")
        elseif (code GREATER 65535)
            _makeasound_hex("${code}" 8 digits)
            string(APPEND result "\\U${digits}")
        else ()
            _makeasound_hex("${code}" 4 digits)
            string(APPEND result "\\u${digits}")
        endif ()
    endforeach ()

    string(APPEND result "\"")
    set(${out_var} "${result}" PARENT_SCOPE)
endfunction()
