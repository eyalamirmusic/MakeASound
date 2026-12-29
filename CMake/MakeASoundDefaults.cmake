# makeasound_default_setup()
#
# What MakeASound configures itself with when it is the top-level project. A
# project that fetches MakeASound gets the same by calling it from its own root
# once the fetch has defined it. Each setting yields to a value already given, so
# a -D on the command line wins.
#
#   The deployment floors: macOS 11.0 and iOS 15.0, eacp's.
macro(makeasound_default_setup)
    # CMake's Darwin module creates CMAKE_OSX_DEPLOYMENT_TARGET as an empty cache
    # entry in project(), so a plain cache set is a no-op and every binary would
    # target the build machine's SDK. Claim the entry only while it is empty.
    if (APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        if (IOS)
            set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING
                    "Minimum iOS version" FORCE)
        else ()
            set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING
                    "Minimum macOS version" FORCE)
        endif ()
    endif ()
endmacro()

# The symbols <target> exports, and nothing else: an Apple exported-symbols list
# or an ELF version script.
function(_makeasound_export_list target file)
    if (APPLE)
        target_link_options(${target} PRIVATE "LINKER:-exported_symbols_list,${file}")
    else ()
        target_link_options(${target} PRIVATE "LINKER:--version-script=${file}")
    endif ()

    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${file}")
endfunction()

# Embeds <plist> as a bare macOS executable's Info.plist: AppKit reads
# __TEXT,__info_plist when there is no bundle (for LSUIElement, say).
function(makeasound_embed_info_plist target plist)
    target_link_options(${target} PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${plist}")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${plist}")
endfunction()

# The Windows target architecture as x86_64, arm64 or x86, or empty if unknown.
function(_makeasound_windows_arch out_var)
    set(arch_id "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")

    if (NOT arch_id)
        set(arch_id "${CMAKE_SYSTEM_PROCESSOR}")
    endif ()

    string(TOUPPER "${arch_id}" arch_id)

    if (arch_id MATCHES "^(X64|AMD64|X86_64)$")
        set(arch x86_64)
    elseif (arch_id MATCHES "^(ARM64|AARCH64)$")
        set(arch arm64)
    elseif (arch_id MATCHES "^(X86|I[3-6]86)$")
        set(arch x86)
    else ()
        set(arch "")
    endif ()

    set(${out_var} "${arch}" PARENT_SCOPE)
endfunction()
