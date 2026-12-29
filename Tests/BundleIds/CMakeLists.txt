# makeasound_add_plugin's bundle identifiers, checked at the CMake level:
#
#   resolve                   the defaults and the per-format overrides, resolved
#                             in script mode (Resolve.cmake)
#   auv3ExtendsTheApp         an AUV3_BUNDLE_ID outside BUNDLE_ID is an error
#   carriedAUv3               an AUv3 carried by another plugin's app (AUV3_APP)
#                             extends that app's identifier
#   carriedAUv3ExtendsItsApp  and one outside it is an error
#   builtBundles              on macOS, the CFBundleIdentifier and the code
#                             signature's identifier of the bundles two fixtures
#                             built (CheckBundles.cmake)
#
# BundleIdOverride replaces every format's identifier, the way a plugin ported
# from Tamber Plug keeps the ids its installed bundles shipped with;
# BundleIdDefault passes none, so the defaults are pinned too. Both are built
# into <build>/BundleIdFixtures, out of every folder a validator sweeps, and are
# never installed.
set(bundle_id_dir "${CMAKE_BINARY_DIR}/BundleIdFixtures")

makeasound_add_plugin(BundleIdOverride
        FORMATS VST3 AU AAX
        OUTPUT_NAME BundleIdOverride
        BUNDLE_ID com.makeasound.tests.bundleid
        VST3_BUNDLE_ID com.tamberplug.BundleIdOverride.vst3plugin
        AU_BUNDLE_ID com.tamberplug.BundleIdOverride.au
        AUV3_BUNDLE_ID com.makeasound.tests.bundleid.extension
        AAX_BUNDLE_ID com.tamberplug.BundleIdOverride.aax
        BUNDLE_DIRECTORY "${bundle_id_dir}"
        NO_INSTALL
        FOLDER Tests/BundleIds
        SOURCES Fixture.cpp)

makeasound_add_plugin(BundleIdDefault
        FORMATS VST3 AU AAX
        OUTPUT_NAME BundleIdDefault
        BUNDLE_DIRECTORY "${bundle_id_dir}"
        NO_INSTALL
        FOLDER Tests/BundleIds
        SOURCES Fixture.cpp)

_makeasound_cmake_script_test(BundleIds/resolve resolve Resolve.cmake)
_makeasound_cmake_script_test(BundleIds/auv3ExtendsTheApp foreignAUv3 Resolve.cmake
        EXPECT_ERROR
        "does[ \n]+not[ \n]+begin[ \n]+with[ \n]+'com\\.makeasound\\.tests\\.bundleid\\.'")
_makeasound_cmake_script_test(BundleIds/carriedAUv3 carriedAUv3 Resolve.cmake)
_makeasound_cmake_script_test(BundleIds/carriedAUv3ExtendsItsApp foreignCarriedAUv3
        Resolve.cmake
        EXPECT_ERROR
        "does[ \n]+not[ \n]+begin[ \n]+with[ \n]+'com\\.makeasound\\.tests\\.app\\.'")

if (APPLE AND NOT IOS)
    set(built_formats "")
    set(bundle_id_targets "")

    foreach (format IN ITEMS VST3 AU AAX)
        if (TARGET BundleIdDefault-${format})
            list(APPEND built_formats ${format})
            list(APPEND bundle_id_targets BundleIdOverride-${format} BundleIdDefault-${format})
        endif ()
    endforeach ()

    # The bundles must exist before the test reads them, so they build with the
    # suite, as the hosting fixtures do.
    add_custom_target(BundleIdFixtures DEPENDS ${bundle_id_targets})
    set_target_properties(BundleIdFixtures PROPERTIES FOLDER Tests/BundleIds)
    set(MAKEASOUND_BUNDLE_ID_FIXTURES BundleIdFixtures PARENT_SCOPE)

    # Commas, since a semicolon would split the argument.
    string(REPLACE ";" "," formats_arg "${built_formats}")

    add_test(NAME CMake/BundleIds/builtBundles
            COMMAND ${CMAKE_COMMAND} -D "DIR=${bundle_id_dir}"
                    -D "FORMATS=${formats_arg}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckBundles.cmake")
endif ()
