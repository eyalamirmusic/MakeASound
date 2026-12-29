include(CPM)

# eacp's WebView is off by default when MakeASound is the top-level project,
# since nothing here uses it; -DEACP_BUILD_WEBVIEW=ON brings it back. A cache
# entry, since CPM shadows this module after the first add. As a dependency,
# eacp's options are the consumer's.
if (PROJECT_IS_TOP_LEVEL AND PROJECT_NAME STREQUAL "MakeASound")
    set(EACP_BUILD_WEBVIEW OFF CACHE BOOL "Build the WebView module")
endif ()

# -DCPM_eacp_SOURCE=<path> uses a local checkout.
CPMAddPackage("gh:eyalamirmusic/eacp#develop")
