# PluginScanner: the console scanner. A sweep, and the worker it relaunches itself
# as, in one binary, which other apps can ship as their scanner. A plain
# executable, not an app bundle: the linker's ad hoc signature is all it needs to
# load third-party bundles here. See Docs/PluginScanning.md for shipping one.
add_executable(PluginScanner Main.cpp)

makeasound_enable_hosting(PluginScanner)
target_link_libraries(PluginScanner PRIVATE MakeASoundScanProtocol eacp-core)
set_makeasound_target_settings(PluginScanner)

# The --help text, embedded. The ResEmbed runtime key is the file's basename, so
# the files must keep their names.
res_embed_add(PluginScanner
        FILES     Resources/Description.txt
                  Resources/Epilogue.txt
        NAMESPACE PluginScannerHelp
        CATEGORY  PluginScannerHelp)

# LSUIElement, or the process and every worker would flash a Dock tile before
# main() could hide it.
if (APPLE)
    makeasound_embed_info_plist(PluginScanner "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")
endif ()
