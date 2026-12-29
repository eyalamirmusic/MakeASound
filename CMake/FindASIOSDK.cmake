# asiosdk: the headers of Steinberg's ASIO SDK 2.3.4 from the audiosdk/asio fork.
# Dual-licensed: the Steinberg ASIO License Agreement or GPLv3. None of the SDK's
# sources are compiled. -DCPM_ASIOSDK_SOURCE=<path> uses a local copy.
if (WIN32)
    include(CPM)

    CPMAddPackage(
            NAME ASIOSDK
            VERSION 2.3.4
            GITHUB_REPOSITORY audiosdk/asio
            GIT_TAG 496a0765b8bb9c26f764f22f9a9712a937177db2
            DOWNLOAD_ONLY YES
            QUIET)

    if (NOT EXISTS "${ASIOSDK_SOURCE_DIR}/common/iasiodrv.h")
        message(FATAL_ERROR "asiosdk: no common/iasiodrv.h under '${ASIOSDK_SOURCE_DIR}'; "
                "CPM_ASIOSDK_SOURCE must name the root of an ASIO SDK")
    endif ()

    message(STATUS "asiosdk: the ASIO SDK is fetched from the audiosdk/asio fork. "
            "An ASIO-enabled binary built with it is GPLv3 unless its author holds "
            "the signed Steinberg ASIO License Agreement.")

    add_library(asiosdk INTERFACE)
    target_include_directories(asiosdk SYSTEM INTERFACE "${ASIOSDK_SOURCE_DIR}/common")
    set_target_properties(asiosdk PROPERTIES FOLDER External/ASIO_SDK)
else ()
    message(STATUS "asiosdk: ASIO is Windows only; MAKEASOUND_ENABLE_ASIO is skipped")
endif ()
