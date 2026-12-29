# makeasound_add_plugin's copy of each bundle into the user's plug-in folder,
# checked in script mode (Install.cmake), so on every platform:
#
#   helper      _makeasound_install_bundle, which every format's install goes
#               through, adds its command only with install_bundles on
#   aaxWindows  the Windows AAX honours NO_INSTALL, and installs into Avid's
#               folder otherwise
_makeasound_cmake_script_test(InstallBundles/helper helper Install.cmake)
_makeasound_cmake_script_test(InstallBundles/aaxWindows aaxWindows Install.cmake)
