# libFLAC 1.5.0 (BSD-3-Clause), the C library only: the FLAC codec for
# MakeASoundFiles, fetched only with MAKEASOUND_BUILD_FLAC and built as the static
# target FLAC by its own CMake. The OPTIONS are set for its tree only, so
# BUILD_TESTING off leaves our tests alone. Out of `all`, never installed, skipped
# when a FLAC target already exists. -DCPM_FLAC_SOURCE=<path> uses a local checkout.
include(CPM)

if (NOT TARGET FLAC)
    CPMAddPackage(
            NAME FLAC
            GITHUB_REPOSITORY xiph/flac
            GIT_TAG 1507800de4b70e21be71f38caa0d9079d0bc6e45
            DOWNLOAD_NO_PROGRESS YES
            EXCLUDE_FROM_ALL YES
            SYSTEM YES
            QUIET
            OPTIONS
            "BUILD_SHARED_LIBS OFF"
            "BUILD_CXXLIBS OFF"
            "BUILD_PROGRAMS OFF"
            "BUILD_EXAMPLES OFF"
            "BUILD_TESTING OFF"
            "BUILD_DOCS OFF"
            "INSTALL_MANPAGES OFF"
            "INSTALL_PKGCONFIG_MODULES OFF"
            "INSTALL_CMAKE_CONFIG_MODULE OFF"
            "WITH_OGG OFF"
            "ENABLE_MULTITHREADING OFF"
            "ENABLE_WERROR OFF"
            "BUILD_UTILS OFF"
    )

    silence_target_warnings(FLAC)
endif ()
