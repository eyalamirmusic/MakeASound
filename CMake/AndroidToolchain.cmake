# What -DCMAKE_SYSTEM_NAME=Android configures with, the same as eacp's own
# CMake/AndroidToolchain.cmake, which this tree cannot include: the toolchain is
# read by project(), before CPM has fetched eacp. The NDK EACP_ANDROID_NDK_VERSION
# names in the SDK, else the one $ANDROID_NDK_HOME, $ANDROID_NDK_ROOT or
# $ANDROID_NDK points at, else the newest NDK in the SDK ($ANDROID_HOME, else
# $ANDROID_SDK_ROOT, else where Android Studio installs it), for arm64-v8a at
# EACP_ANDROID_MIN_SDK (eacp's default, 33) unless the configure names others.

set(makeasound_android_sdk "$ENV{ANDROID_HOME}")

if (NOT makeasound_android_sdk)
    set(makeasound_android_sdk "$ENV{ANDROID_SDK_ROOT}")
endif ()

if (NOT makeasound_android_sdk)
    if (CMAKE_HOST_WIN32)
        set(makeasound_android_sdk "$ENV{LOCALAPPDATA}/Android/Sdk")
    elseif (CMAKE_HOST_APPLE)
        set(makeasound_android_sdk "$ENV{HOME}/Library/Android/sdk")
    else ()
        set(makeasound_android_sdk "$ENV{HOME}/Android/Sdk")
    endif ()
endif ()

file(TO_CMAKE_PATH "${makeasound_android_sdk}" makeasound_android_sdk)

if (NOT EACP_ANDROID_MIN_SDK)
    set(EACP_ANDROID_MIN_SDK 33)
endif ()

set(ANDROID_ABI arm64-v8a CACHE STRING "The ABI this build targets")
set(ANDROID_PLATFORM android-${EACP_ANDROID_MIN_SDK} CACHE STRING
        "The API level this build targets")

set(makeasound_android_ndk "$ENV{ANDROID_NDK_HOME}")

if (NOT makeasound_android_ndk)
    set(makeasound_android_ndk "$ENV{ANDROID_NDK_ROOT}")
endif ()

if (NOT makeasound_android_ndk)
    set(makeasound_android_ndk "$ENV{ANDROID_NDK}")
endif ()

if (EACP_ANDROID_NDK_VERSION)
    set(makeasound_android_ndk
            "${makeasound_android_sdk}/ndk/${EACP_ANDROID_NDK_VERSION}")
elseif (NOT makeasound_android_ndk)
    file(GLOB ndks LIST_DIRECTORIES true "${makeasound_android_sdk}/ndk/*")
    list(SORT ndks COMPARE NATURAL)

    foreach (ndk IN LISTS ndks)
        if (EXISTS "${ndk}/build/cmake/android.toolchain.cmake")
            set(makeasound_android_ndk "${ndk}")
        endif ()
    endforeach ()
endif ()

file(TO_CMAKE_PATH "${makeasound_android_ndk}" makeasound_android_ndk)
set(makeasound_ndk_toolchain
        "${makeasound_android_ndk}/build/cmake/android.toolchain.cmake")

if (NOT EXISTS "${makeasound_ndk_toolchain}")
    message(FATAL_ERROR
            "No Android NDK found (looked for '${makeasound_ndk_toolchain}'): "
            "install one with Android Studio's SDK Manager, set ANDROID_HOME to "
            "an SDK that has one, or ANDROID_NDK_HOME to an NDK.")
endif ()

include("${makeasound_ndk_toolchain}")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
        EACP_ANDROID_NDK_VERSION EACP_ANDROID_MIN_SDK)
