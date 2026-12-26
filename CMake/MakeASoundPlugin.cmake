# makeasound_add_plugin(<Name>
#         FORMATS <format>...
#         SOURCES <file>...
#         [OUTPUT_NAME <display name>]
#         [BUNDLE_ID <reverse.dns.id>]
#         [VST3_BUNDLE_ID <id>] [AU_BUNDLE_ID <id>] [AUV3_BUNDLE_ID <id>]
#         [AAX_BUNDLE_ID <id>] [CLAP_BUNDLE_ID <id>]
#         [COMPANY <vendor>]
#         [VERSION <x.y.z>]
#         [AAX_WCGUID <PACE wrap configuration guid>]
#         [FOLDER <ide folder>]
#         [BUNDLE_DIRECTORY <dir>]
#         [NO_AUDIO_INPUT]
#         [NO_INSTALL]
#         [HOSTS_PLUGINS]
#         [WEB_THREADS]
#         [AUV3_APP <Name of another plugin>]
#         [ORIENTATION <portrait|landscape>]
#         [DEVICE_FAMILY <iphone|ipad>...]
#         [STANDALONE_SOURCES <file>... [STANDALONE_LIBRARIES <target>...]])
#
# Builds the plugin's sources once as the static core <Name>, linked into one
# target per format: <Name>-Standalone, an app; <Name>-VST3, a module built into
# the bundle <build>/VST3/<OUTPUT_NAME>.vst3; and on macOS <Name>-AU, a module
# built into <build>/AU/<OUTPUT_NAME>.component, whose Info.plist <Name>-AUPlistGen
# writes from describeModule() after every link; and with MAKEASOUND_BUILD_AAX on
# macOS or Windows x64 <Name>-AAX, a module built into
# <build>/AAX/<OUTPUT_NAME>.aaxplugin; and with MAKEASOUND_BUILD_CLAP on the
# desktop <Name>-CLAP, a module built as
# <build>/CLAP/<OUTPUT_NAME>.clap: on macOS a bundle laid out by hand, its plist
# configured here, elsewhere the shared library itself, named .clap, exporting
# clap_entry alone, its plugin ids "<BUNDLE_ID>.<plugin code>" unless the
# description names a clapId. The company and display name go into eacp's
# embedded app info; the app's settings are filed under the module's vendor and
# the plugin's name. VERSION (default 1.0.0) is the app's and the
# VST3 bundle's version string; a VST3 host reads the version from the factory
# instead, and the AU bundle takes ModuleDescription::version. On Windows every
# plug-in binary (the VST3's .vst3, the AAX's .aaxplugin, the .clap) also carries
# a VERSIONINFO resource, so an installer can read the version from the file:
# FileVersion and ProductVersion are VERSION as given, the numeric FILEVERSION
# its leading numbers (1 to 4 of them, the rest 0; see
# _makeasound_windows_version_fields), ProductName, FileDescription and
# InternalName OUTPUT_NAME, CompanyName COMPANY (default MakeASound). The
# standalone's comes from eacp_embed_app_info. Every target
# goes in the IDE folder <Name>, nested under CMAKE_FOLDER when the caller set
# one, unless FOLDER names another. A format whose library was not built is
# skipped silently; targets are global, so this works from a CPM
# consumer's directory too. With MAKEASOUND_INSTALL_PLUGINS on, each plug-in
# bundle is also copied into the user's plug-in folder after every build, unless
# NO_INSTALL keeps this plugin's bundles in the build tree whatever the option
# says. BUNDLE_DIRECTORY replaces <build> as the folder the VST3, AU and AAX
# folders are made in, for bundles that must stay out of <build>/VST3 and
# <build>/AU (the hosting tests' fixtures, which a validator sweep of those
# folders must not see).
# AAX_WCGUID, with MAKEASOUND_PACE_SIGN_ID set and wraptool at
# MAKEASOUND_PACE_WRAPTOOL, has PACE sign the AAX bundle after the build, as
# MAKEASOUND_PACE_ACCOUNT or wraptool's default account. On Windows wraptool runs
# MAKEASOUND_PACE_SIGNTOOL, through Artifact Signing when
# MAKEASOUND_PACE_SIGNING_DLIB and MAKEASOUND_PACE_SIGNING_METADATA are set (no
# MAKEASOUND_PACE_SIGN_ID needed; either one set but a file missing leaves the
# bundle unsigned), else with the certificate whose thumbprint is
# MAKEASOUND_PACE_SIGN_ID, then verifies the signed DLL. Each wraptool run is
# stopped after MAKEASOUND_PACE_TIMEOUT seconds. MAKEASOUND_PACE_REQUIRED makes an
# unsigned bundle a FATAL_ERROR at configure and a failed or stopped signing a
# failed build.
#
# BUNDLE_ID (default com.makeasound.<name>, lowercased) is the app's identifier,
# and each plug-in bundle's is it plus the format's suffix: <BUNDLE_ID>.vst3,
# .component, .auv3, .aaxplugin and .clap, one per format, since the macOS
# Installer resolves a package's components by bundle id. VST3_BUNDLE_ID,
# AU_BUNDLE_ID, AUV3_BUNDLE_ID, AAX_BUNDLE_ID and CLAP_BUNDLE_ID replace one
# format's whole identifier, for a
# plugin ported from another framework whose installed bundles must keep the id
# they shipped with. They set only the bundle's CFBundleIdentifier, and so its
# code signature's identifier: the Objective-C class suffixes, the AAX effect
# ids and the CLAP plugin ids still derive from BUNDLE_ID, which is identity a
# host stores. An extension's
# identifier must extend its app's, so AUV3_BUNDLE_ID must begin with
# <BUNDLE_ID>. (FATAL_ERROR otherwise).
#
# On Apple the app's plist carries NSMicrophoneUsageDescription, which the
# standalone needs the moment a user picks an input, unless NO_AUDIO_INPUT says
# the plugin declares no input bus (an instrument), whose settings then offer no
# input and which never asks for the microphone. The layout is only known at run
# time, so the flag is the caller's to keep true. On iOS the plist also gains
# UIBackgroundModes audio, so the plugin keeps playing behind another app.
#
# On Android the standalone is the only format: <Name>-Standalone is an eacp app
# (eacp_add_app), the shared library NativeActivity loads, with a module of its
# own in <build>/AndroidStudio, named OUTPUT_NAME, its package BUNDLE_ID, and
# its manifest asking for RECORD_AUDIO unless NO_AUDIO_INPUT.
#
# On the web it is eacp's app too. WEB_THREADS makes it an eacp THREADS
# executable, which also plays through an AudioWorklet (falling back to the
# ScriptProcessor) and loads only from a cross-origin isolated page; ignored
# elsewhere.
#
# ORIENTATION and DEVICE_FAMILY shape the iOS app and are ignored elsewhere, bar
# ORIENTATION, which locks the Android app too.
# ORIENTATION locks the app to one orientation (UISupportedInterfaceOrientations),
# landscape being either way up, as eacp_add_app's does; unset, the device rotates
# it. DEVICE_FAMILY names the devices the app and its AUv3 install on, iphone,
# ipad or both, the default; an AUv3 another plugin puts in the app (AUV3_APP)
# installs on the same. iPad multitasking needs every orientation, so an iPad
# app that names ORIENTATION must also opt out of it with UIRequiresFullScreen,
# which is the caller's to add to the plist (eacp_add_plist_entries).
#
# HOSTS_PLUGINS marks a plugin that loads third-party plugins inside itself. Its
# AU components declare `resourceUsage` (network client and read-write access to
# any file) instead of `sandboxSafe`: in a sandboxed AU host such as Logic's
# AUHostingService, a plugin hosted inside it inherits its sandbox and would
# otherwise be denied its own content and licence files. The keys are Tamber
# Plug's, so a port keeps them. Only the AU v2 component reads it.
#
# STANDALONE_SOURCES replaces the default app's main with the plugin's own: the
# sources define main() and the app class, composing StandaloneHost and any of
# the pieces in <MakeASound/Plugin/Standalone/MakeASoundStandalone.h>, and
# STANDALONE_LIBRARIES is whatever else they link. The executable still links
# MakeASoundStandalone, so the pieces are there to take and the default app's
# objects, unreferenced, stay out of it; the bundle, plist, microphone string and
# signing are the same as the default app's.
#
# AUv3 is iOS's AU: <Name>-AUv3, an app extension inside the standalone app at
# <OUTPUT_NAME>.app/PlugIns/<OUTPUT_NAME>.appex, identifier AUV3_BUNDLE_ID, so it
# needs Standalone in the same call (a custom app included) and is skipped off
# iOS. The appex is an executable of its own over NSExtensionMain linking the
# static core again. Its Info.plist comes from describeModule(), which
# an iOS binary cannot run on the build machine to read: the first plugin with
# AUv3 adds MakeASoundDescribeBuild, an ExternalProject that configures this same
# top-level project for macOS with MAKEASOUND_DESCRIBE_BUILD on, CPM pointed at the
# sources this tree already fetched, and builds <Name>-Describe for each, the core
# again from the same sources plus MakeASoundAUDescribe; the plugin's sources must
# therefore build for macOS too. MAKEASOUND_DESCRIBE_CMAKE_ARGS adds arguments to
# that configure. Under Ninja the bundles are laid out by hand and signed ad hoc,
# inside out, for the simulator and left unsigned for a device; under Xcode the app
# embeds the extension and Xcode signs both: automatically for MAKEASOUND_IOS_TEAM,
# otherwise ad hoc for the simulator and not at all for a device.
#
# AUV3_APP names another plugin whose app carries this one's AUv3 instead, for an
# app that ships more than one extension (an instrument and its MIDI effect): the
# extension goes into <that OUTPUT_NAME>.app/PlugIns/<OUTPUT_NAME>.appex, and
# FORMATS names AUv3 without Standalone, which the other plugin's call has and
# must have made first. AUV3_BUNDLE_ID must then extend that app's BUNDLE_ID, and
# defaults to <that BUNDLE_ID>.<name, lowercased>.auv3. The extension installs on
# that app's DEVICE_FAMILY, and this call names neither DEVICE_FAMILY nor
# ORIENTATION, which shape the app (FATAL_ERROR otherwise). The extension's code
# and class names are still this plugin's own.

# The Apple development team an iOS tree signs with under the Xcode generator. A
# consumer must set it for a signed device build or an archive to export: empty,
# a device build is not signed, whatever CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM
# says, since the targets' own signing settings override the project's.
set(MAKEASOUND_IOS_TEAM "" CACHE STRING
        "Apple development team id for signing iOS apps and their AUv3 under Xcode")
set(MAKEASOUND_DESCRIBE_CMAKE_ARGS "" CACHE STRING
        "Extra configure arguments for an iOS tree's host build of the AUv3 plist tools")

function(makeasound_add_plugin name)
    set(one_value OUTPUT_NAME BUNDLE_ID VST3_BUNDLE_ID AU_BUNDLE_ID AUV3_BUNDLE_ID
            AAX_BUNDLE_ID CLAP_BUNDLE_ID COMPANY VERSION AAX_WCGUID FOLDER
            BUNDLE_DIRECTORY AUV3_APP ORIENTATION)
    cmake_parse_arguments(PARSE_ARGV 1 ARG
            "NO_AUDIO_INPUT;NO_INSTALL;HOSTS_PLUGINS;WEB_THREADS"
            "${one_value}"
            "FORMATS;SOURCES;STANDALONE_SOURCES;STANDALONE_LIBRARIES;DEVICE_FAMILY")

    if (NOT ARG_SOURCES)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): no SOURCES")
    endif ()

    if (NOT ARG_FORMATS)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): no FORMATS")
    endif ()

    if ((ARG_STANDALONE_SOURCES OR ARG_STANDALONE_LIBRARIES)
            AND NOT "Standalone" IN_LIST ARG_FORMATS)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): STANDALONE_SOURCES "
                "or STANDALONE_LIBRARIES without the Standalone format")
    endif ()

    if (ARG_AUV3_APP)
        if (NOT "AUv3" IN_LIST ARG_FORMATS OR "Standalone" IN_LIST ARG_FORMATS)
            message(FATAL_ERROR "makeasound_add_plugin(${name}): AUV3_APP needs the "
                    "AUv3 format and no Standalone, as ${ARG_AUV3_APP}'s app "
                    "carries it")
        endif ()

        if (NOT TARGET ${ARG_AUV3_APP})
            message(FATAL_ERROR "makeasound_add_plugin(${name}): AUV3_APP "
                    "${ARG_AUV3_APP} is not a plugin added before this one")
        endif ()

        get_target_property(ARG_AUV3_APP_BUNDLE_ID ${ARG_AUV3_APP}
                MAKEASOUND_BUNDLE_ID)
        get_target_property(ARG_AUV3_APP_DEVICE_FAMILY ${ARG_AUV3_APP}
                MAKEASOUND_IOS_DEVICE_FAMILY)
    elseif ("AUv3" IN_LIST ARG_FORMATS AND NOT "Standalone" IN_LIST ARG_FORMATS)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): AUv3 without the "
                "Standalone format, the app that carries it, or AUV3_APP")
    endif ()

    if (ARG_STANDALONE_LIBRARIES AND NOT ARG_STANDALONE_SOURCES)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): STANDALONE_LIBRARIES "
                "without STANDALONE_SOURCES")
    endif ()

    if (NOT ARG_OUTPUT_NAME)
        set(ARG_OUTPUT_NAME "${name}")
    endif ()

    _makeasound_bundle_ids(${name})
    _makeasound_ios_shape(${name})

    if (NOT ARG_COMPANY)
        set(ARG_COMPANY "MakeASound")
    endif ()

    if (NOT ARG_VERSION)
        set(ARG_VERSION "1.0.0")
    endif ()

    if (NOT ARG_BUNDLE_DIRECTORY)
        set(ARG_BUNDLE_DIRECTORY "${CMAKE_BINARY_DIR}")
    endif ()

    # Read by the format helpers below, which see this function's ARG_* variables.
    if (MAKEASOUND_INSTALL_PLUGINS AND NOT ARG_NO_INSTALL)
        set(install_bundles ON)
    else ()
        set(install_bundles OFF)
    endif ()

    if (NOT ARG_FOLDER)
        if (CMAKE_FOLDER)
            set(ARG_FOLDER "${CMAKE_FOLDER}/${name}")
        else ()
            set(ARG_FOLDER "${name}")
        endif ()
    endif ()

    add_library(${name} STATIC ${ARG_SOURCES})
    target_link_libraries(${name} PUBLIC MakeASoundPlugin)
    # Position independent because the VST3 module links it on Linux.
    # MAKEASOUND_FORMATS: the formats asked for, built here or not, which
    # makeasound_add_allocation_tests reads (an AUv3 is measured on macOS too).
    # MAKEASOUND_BUNDLE_ID and MAKEASOUND_IOS_DEVICE_FAMILY: what another
    # plugin's AUV3_APP extension extends and installs on.
    set_target_properties(${name} PROPERTIES
            FOLDER "${ARG_FOLDER}"
            POSITION_INDEPENDENT_CODE ON
            MAKEASOUND_FORMATS "${ARG_FORMATS}"
            MAKEASOUND_BUNDLE_ID "${ARG_BUNDLE_ID}"
            MAKEASOUND_IOS_DEVICE_FAMILY "${ARG_IOS_DEVICE_FAMILY}")
    makeasound_library_settings(${name})

    # An iOS tree's host sub-build: the core and, for an AUv3, its plist tool.
    if (MAKEASOUND_DESCRIBE_BUILD)
        if ("AUv3" IN_LIST ARG_FORMATS)
            _makeasound_add_describe(${name})
        endif ()

        return()
    endif ()

    foreach (format IN LISTS ARG_FORMATS)
        if (format STREQUAL "Standalone")
            if (NOT TARGET MakeASoundStandalone)
                continue()
            endif ()

            if (ARG_STANDALONE_SOURCES)
                set(standalone_sources ${ARG_STANDALONE_SOURCES})
            else ()
                get_target_property(standalone_sources MakeASoundStandalone
                        MAKEASOUND_STANDALONE_MAIN)
            endif ()

            set(target ${name}-Standalone)

            # On Android the shared library NativeActivity loads, with its module
            # in eacp's Android Studio project. On the web eacp's app has the web
            # link options and a page of its own.
            if (EMSCRIPTEN)
                set(threads)

                if (ARG_WEB_THREADS)
                    set(threads THREADS)
                endif ()

                eacp_add_app(${target} ${standalone_sources}
                        BUNDLE_ID "${ARG_BUNDLE_ID}"
                        DISPLAY_NAME "${ARG_OUTPUT_NAME}"
                        VERSION "${ARG_VERSION}"
                        ${threads})
            elseif (ANDROID)
                if (ARG_NO_AUDIO_INPUT)
                    set(permissions)
                else ()
                    set(permissions PERMISSIONS RECORD_AUDIO)
                endif ()

                eacp_add_app(${target} ${standalone_sources}
                        BUNDLE_ID "${ARG_BUNDLE_ID}"
                        DISPLAY_NAME "${ARG_OUTPUT_NAME}"
                        VERSION "${ARG_VERSION}"
                        ORIENTATION "${ARG_ORIENTATION}"
                        ${permissions})
            else ()
                add_executable(${target} ${standalone_sources})
            endif ()
            # The format before the core: the core defines describeModule(), which the
            # format references, and a single-pass linker resolves left to right.
            # MakeASoundStandaloneCore by name, since the reference is there and a
            # transitive dependency would land after the core.
            target_link_libraries(${target} PRIVATE
                    MakeASoundStandalone MakeASoundStandaloneCore
                    ${ARG_STANDALONE_LIBRARIES} ${name})

            # Set before eacp_set_gui_subsystem, which reads the EACP_* into
            # AppInfo. The .pdb and .lib are named apart from the core's, which
            # share the folder and, when OUTPUT_NAME is <name>, the name (LNK1149).
            set_target_properties(${target} PROPERTIES
                    FOLDER "${ARG_FOLDER}"
                    OUTPUT_NAME "${ARG_OUTPUT_NAME}"
                    ARCHIVE_OUTPUT_NAME "${ARG_OUTPUT_NAME}-Standalone"
                    PDB_NAME "${ARG_OUTPUT_NAME}-Standalone"
                    MACOSX_BUNDLE_BUNDLE_NAME "${ARG_OUTPUT_NAME}"
                    EACP_COMPANY_NAME "${ARG_COMPANY}"
                    EACP_APP_VERSION "${ARG_VERSION}")

            # NativeActivity loads lib<target>.so, the name eacp's manifest gives.
            if (ANDROID)
                set_target_properties(${target} PROPERTIES OUTPUT_NAME ${target})
            endif ()

            if (APPLE)
                set_target_properties(${target} PROPERTIES
                        MACOSX_BUNDLE TRUE
                        MACOSX_BUNDLE_GUI_IDENTIFIER "${ARG_BUNDLE_ID}"
                        MACOSX_BUNDLE_BUNDLE_VERSION "${ARG_VERSION}"
                        MACOSX_BUNDLE_SHORT_VERSION_STRING "${ARG_VERSION}"
                        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${ARG_BUNDLE_ID}"
                        # Installed, so that `xcodebuild archive` keeps it: the
                        # archive holds only installed products, and CMake leaves
                        # an app's INSTALL_PATH empty, which Xcode reads as
                        # SKIP_INSTALL, archiving nothing it could export. On
                        # macOS too, for a Developer ID or App Store archive. The
                        # extensions an iOS app embeds stay SKIP_INSTALL.
                        XCODE_ATTRIBUTE_INSTALL_PATH "$(LOCAL_APPS_DIR)"
                        XCODE_ATTRIBUTE_SKIP_INSTALL NO)
            endif ()

            eacp_set_gui_subsystem(${target})
            set_default_target_setting(${target})

            if (APPLE AND NOT ARG_NO_AUDIO_INPUT)
                eacp_add_plist_entries(${target} NSMicrophoneUsageDescription
                        "${ARG_OUTPUT_NAME} processes audio from the input you pick.")
            endif ()

            # An array even with one item, which eacp_add_plist_entries cannot write.
            if (IOS)
                eacp_plist_array(modes audio)
                eacp_append_plist_xml(${target}
                        "\t<key>UIBackgroundModes</key>\n\t${modes}\n")
            endif ()

            if (IOS AND ARG_IOS_ORIENTATIONS)
                eacp_plist_array(orientations ${ARG_IOS_ORIENTATIONS})
                set(key UISupportedInterfaceOrientations)
                eacp_append_plist_xml(${target}
                        "\t<key>${key}</key>\n\t${orientations}\n")
            elseif (IOS)
                # Unlocked, named as Xcode's templates do: iPad multitasking
                # needs every orientation, and Xcode warns on an app without.
                eacp_plist_array(phone UIInterfaceOrientationPortrait
                        UIInterfaceOrientationLandscapeLeft
                        UIInterfaceOrientationLandscapeRight)
                eacp_plist_array(pad UIInterfaceOrientationPortrait
                        UIInterfaceOrientationPortraitUpsideDown
                        UIInterfaceOrientationLandscapeLeft
                        UIInterfaceOrientationLandscapeRight)
                set(key UISupportedInterfaceOrientations)
                eacp_append_plist_xml(${target} "\t<key>${key}</key>\n\t${phone}\n")
                eacp_append_plist_xml(${target}
                        "\t<key>${key}~ipad</key>\n\t${pad}\n")
            endif ()

            if (IOS)
                _makeasound_ios_bundle(${target} APPL)
            elseif (APPLE)
                add_custom_command(TARGET ${target} POST_BUILD
                        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:${target}>"
                        VERBATIM)
            endif ()
        elseif (format STREQUAL "AUv3")
            # After the loop, which may not have made the app yet.
            continue()
        elseif (format STREQUAL "VST3")
            if (NOT TARGET MakeASoundVST3)
                continue()
            endif ()

            _makeasound_add_vst3(${name})
        elseif (format STREQUAL "AU")
            if (NOT TARGET MakeASoundAU)
                continue()
            endif ()

            _makeasound_add_au(${name})
        elseif (format STREQUAL "AAX")
            if (NOT TARGET MakeASoundAAX)
                continue()
            endif ()

            _makeasound_add_aax(${name})
        elseif (format STREQUAL "CLAP")
            if (NOT TARGET MakeASoundCLAP)
                continue()
            endif ()

            _makeasound_add_clap(${name})
        else ()
            message(FATAL_ERROR
                    "makeasound_add_plugin(${name}): unknown format '${format}'")
        endif ()
    endforeach ()

    if ("AUv3" IN_LIST ARG_FORMATS)
        if (ARG_AUV3_APP)
            set(app ${ARG_AUV3_APP}-Standalone)
        else ()
            set(app ${name}-Standalone)
        endif ()

        if (IOS AND TARGET MakeASoundAUv3 AND TARGET ${app})
            _makeasound_add_auv3(${name} ${app})
        endif ()
    endif ()
endfunction()

# Resolves the caller's ARG_BUNDLE_ID and each format's ARG_<FORMAT>_BUNDLE_ID,
# defaulting a format's to <BUNDLE_ID>.<suffix>, and checks that the AUv3's
# extends the app's: ARG_AUV3_APP_BUNDLE_ID, the AUV3_APP's identifier, when
# another plugin's app carries it. Needs no target, so it runs in script mode
# too, which is how the tests reach it (Tests/BundleIds/Resolve.cmake).
function(_makeasound_bundle_ids name)
    if (NOT ARG_BUNDLE_ID)
        string(TOLOWER "com.makeasound.${name}" ARG_BUNDLE_ID)
    endif ()

    if (ARG_AUV3_APP_BUNDLE_ID)
        set(app_id "${ARG_AUV3_APP_BUNDLE_ID}")

        if (NOT ARG_AUV3_BUNDLE_ID)
            string(TOLOWER "${name}" lower_name)
            set(ARG_AUV3_BUNDLE_ID "${app_id}.${lower_name}.auv3")
        endif ()
    else ()
        set(app_id "${ARG_BUNDLE_ID}")
    endif ()

    foreach (pair VST3:vst3 AU:component AUV3:auv3 AAX:aaxplugin CLAP:clap)
        string(REPLACE ":" ";" pair "${pair}")
        list(GET pair 0 format)
        list(GET pair 1 suffix)

        if (NOT ARG_${format}_BUNDLE_ID)
            set(ARG_${format}_BUNDLE_ID "${ARG_BUNDLE_ID}.${suffix}")
        endif ()

        set(ARG_${format}_BUNDLE_ID "${ARG_${format}_BUNDLE_ID}" PARENT_SCOPE)
    endforeach ()

    # iOS refuses to install an app whose extension's identifier is not the app's
    # followed by a dot and more.
    string(LENGTH "${app_id}." prefix_length)
    string(SUBSTRING "${ARG_AUV3_BUNDLE_ID}" 0 ${prefix_length} prefix)
    string(LENGTH "${ARG_AUV3_BUNDLE_ID}" auv3_length)

    if (NOT prefix STREQUAL "${app_id}." OR auv3_length LESS_EQUAL prefix_length)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): AUV3_BUNDLE_ID "
                "'${ARG_AUV3_BUNDLE_ID}' does not begin with '${app_id}.', "
                "the identifier of the app that carries it")
    endif ()

    set(ARG_BUNDLE_ID "${ARG_BUNDLE_ID}" PARENT_SCOPE)
endfunction()

# Resolves the caller's ORIENTATION and DEVICE_FAMILY into what the plists and
# Xcode take: ARG_IOS_ORIENTATIONS, the UIInterfaceOrientation names (empty for
# no lock), and ARG_IOS_DEVICE_FAMILY, Apple's family numbers (1 iPhone, 2 iPad).
# An AUv3 carried by another plugin's app takes that app's families,
# ARG_AUV3_APP_DEVICE_FAMILY, and names neither argument: both are the app's.
# Checked on every platform, so a typo fails a macOS configure too. Needs no
# target, so the tests reach it in script mode (Tests/IOSShape/Resolve.cmake).
function(_makeasound_ios_shape name)
    if (ARG_AUV3_APP_DEVICE_FAMILY)
        if (ARG_ORIENTATION OR ARG_DEVICE_FAMILY)
            message(FATAL_ERROR "makeasound_add_plugin(${name}): ORIENTATION and "
                    "DEVICE_FAMILY shape the app, so they belong to the call that "
                    "makes the AUV3_APP")
        endif ()

        set(ARG_IOS_ORIENTATIONS "" PARENT_SCOPE)
        set(ARG_IOS_DEVICE_FAMILY "${ARG_AUV3_APP_DEVICE_FAMILY}" PARENT_SCOPE)
        return()
    endif ()

    if (ARG_ORIENTATION STREQUAL "portrait")
        set(orientations UIInterfaceOrientationPortrait)
    elseif (ARG_ORIENTATION STREQUAL "landscape")
        set(orientations UIInterfaceOrientationLandscapeLeft
                UIInterfaceOrientationLandscapeRight)
    elseif (ARG_ORIENTATION)
        message(FATAL_ERROR "makeasound_add_plugin(${name}): ORIENTATION is "
                "portrait or landscape, not '${ARG_ORIENTATION}'")
    else ()
        set(orientations "")
    endif ()

    if (NOT ARG_DEVICE_FAMILY)
        set(ARG_DEVICE_FAMILY iphone ipad)
    endif ()

    set(families "")

    foreach (device IN LISTS ARG_DEVICE_FAMILY)
        if (device STREQUAL "iphone")
            list(APPEND families 1)
        elseif (device STREQUAL "ipad")
            list(APPEND families 2)
        else ()
            message(FATAL_ERROR "makeasound_add_plugin(${name}): DEVICE_FAMILY "
                    "takes iphone and ipad, not '${device}'")
        endif ()
    endforeach ()

    list(REMOVE_DUPLICATES families)
    list(SORT families)

    set(ARG_IOS_ORIENTATIONS "${orientations}" PARENT_SCOPE)
    set(ARG_IOS_DEVICE_FAMILY "${families}" PARENT_SCOPE)
endfunction()

# Copies <bundle> into <dest_dir> after every build of <target>, through
# InstallPluginBundle.cmake, when the caller's install_bundles is on: off under
# NO_INSTALL or with MAKEASOUND_INSTALL_PLUGINS off. Every format installs through
# this, last, after its signing. The tests reach it in script mode
# (Tests/InstallBundles/Install.cmake).
function(_makeasound_install_bundle target bundle dest_dir)
    if (NOT install_bundles)
        return()
    endif ()

    add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -D "SOURCE=${bundle}" -D "DEST_DIR=${dest_dir}"
                    -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/InstallPluginBundle.cmake"
            VERBATIM)
endfunction()

# <Name>-<format>: a module linking MakeASound<format>Entry's objects, then the
# format, then the core, which defines the describeModule() the format references
# (a single-pass linker resolves left to right), then LIBRARIES. Reads the
# caller's ARG_* variables. $<1:...> keeps a multi-config generator from
# appending a per-config folder. On Windows the import library, .exp and .pdb
# stay out of the bundle, each named apart from the other formats' and the
# standalone's, which share the output name and folder: two links writing one
# .pdb fail (LNK1201), link.exe will not write over an input such as the core
# archive <OUTPUT_NAME>.lib (LNK1149), and another module's .exp is held open
# (LNK1104).
function(_makeasound_add_format_module name format bundle)
    cmake_parse_arguments(PARSE_ARGV 3 MODULE "" "" "SOURCES;LIBRARIES")
    set(target ${name}-${format})

    add_library(${target} MODULE ${MODULE_SOURCES})
    target_link_libraries(${target} PRIVATE
            MakeASound${format}Entry MakeASound${format} ${name} ${MODULE_LIBRARIES})
    set_target_properties(${target} PROPERTIES
            FOLDER "${ARG_FOLDER}"
            OUTPUT_NAME "${ARG_OUTPUT_NAME}"
            PREFIX ""
            INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE
            ARCHIVE_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>"
            ARCHIVE_OUTPUT_NAME "${ARG_OUTPUT_NAME}-${format}"
            PDB_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>"
            PDB_NAME "${ARG_OUTPUT_NAME}-${format}"
            COMPILE_PDB_NAME "${ARG_OUTPUT_NAME}-${format}"
            MAKEASOUND_${format}_BUNDLE "${bundle}")
endfunction()

# <target>-Info.plist, configured from a hand-laid bundle's template, whose
# @<prefix>_*@ variables are the caller's ARG_* identity.
function(_makeasound_configure_bundle_plist target template prefix bundle_id out_var)
    set(${prefix}_EXECUTABLE "${ARG_OUTPUT_NAME}")
    set(${prefix}_BUNDLE_ID "${bundle_id}")
    set(${prefix}_BUNDLE_NAME "${ARG_OUTPUT_NAME}")
    set(${prefix}_VERSION "${ARG_VERSION}")
    set(${prefix}_COPYRIGHT "${ARG_COMPANY}")
    set(plist "${CMAKE_CURRENT_BINARY_DIR}/${target}-Info.plist")
    configure_file("${template}" "${plist}" @ONLY)
    set(${out_var} "${plist}" PARENT_SCOPE)
endfunction()

# The FILEVERSION and PRODUCTVERSION of a Windows VERSIONINFO, four 16-bit fields
# joined by commas, from VERSION's leading dotted numbers after an optional v or
# V: 1 to 4 of them, the missing ones 0, anything after them ("-beta2") ignored,
# since the strings keep VERSION whole. Leading zeros are dropped, as rc reads 010
# as octal. A VERSION the resource cannot carry is a WARNING, never an error, so a
# configure that passes elsewhere passes on Windows too: past four numbers only
# the first four are kept; with no leading number, or one over 65535 (a date such
# as 20261218), the fields are 0,0,0,0. Needs no target, so the tests run it in
# script mode (Tests/VersionInfo/Resource.cmake).
function(_makeasound_windows_version_fields version out_var)
    string(REGEX MATCH "^[vV]?([0-9]+(\\.[0-9]+)*)" numeric "${version}")
    set(numeric "${CMAKE_MATCH_1}")

    if (numeric STREQUAL "")
        message(WARNING "VERSION '${version}' does not begin with a number, so "
                "the Windows version resource's numeric version is 0.0.0.0")
        set(${out_var} "0,0,0,0" PARENT_SCOPE)
        return()
    endif ()

    string(REPLACE "." ";" fields "${numeric}")
    list(LENGTH fields count)

    if (count GREATER 4)
        message(WARNING "VERSION '${version}' has more than the 4 numbers a "
                "Windows version resource holds; it keeps the first 4")
        list(SUBLIST fields 0 4 fields)
    endif ()

    set(result)

    foreach (field IN LISTS fields)
        string(REGEX REPLACE "^0+([0-9])" "\\1" field "${field}")
        string(LENGTH "${field}" digits)

        if (digits GREATER 5 OR field GREATER 65535)
            message(WARNING "VERSION '${version}': ${field} is over 65535, the "
                    "largest number a Windows version resource holds, so its "
                    "numeric version is 0.0.0.0")
            set(${out_var} "0,0,0,0" PARENT_SCOPE)
            return()
        endif ()

        list(APPEND result "${field}")
    endforeach ()

    list(APPEND result 0 0 0)
    list(SUBLIST result 0 4 result)
    list(JOIN result "," result)
    set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

# VALUE, UTF-8, as the body of a wide .rc string literal (L"...") in ASCII alone:
# a backslash doubled, a quote doubled (rc's own escape), a line break or tab made
# a space, and every character past ASCII a \xHHHH UTF-16 escape, two (a
# surrogate pair) past U+FFFF, U+FFFD for a malformed byte. Always four digits,
# so a hex digit after one is never read into it. ASCII because UTF-8 bytes do
# not reach every RC compiler intact: llvm-rc ignores #pragma code_page, and
# CMake's llvm-rc rule (cmake_llvm_rc) passes the file through the C compiler's
# preprocessor and rewrites its output, so even llvm-rc's -c65001 still finds
# bytes it rejects. rc.exe, llvm-rc and windres all read the escapes.
function(_makeasound_rc_string value out_var)
    string(REPLACE "\\" "\\\\" value "${value}")
    string(REPLACE "\"" "\"\"" value "${value}")
    string(REGEX REPLACE "[\r\n\t]" " " value "${value}")
    _makeasound_utf8_code_points("${value}" codes)
    set(result "")

    foreach (code IN LISTS codes)
        if (code LESS 128)
            string(ASCII ${code} char)
            string(APPEND result "${char}")
            continue()
        endif ()

        if (code GREATER 65535)
            math(EXPR code "${code} - 65536")
            math(EXPR high "55296 + (${code} >> 10)")
            math(EXPR low "56320 + (${code} & 1023)")
            set(units ${high} ${low})
        else ()
            set(units ${code})
        endif ()

        foreach (unit IN LISTS units)
            _makeasound_hex("${unit}" 4 unit)
            string(APPEND result "\\x${unit}")
        endforeach ()
    endforeach ()

    set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

# NUMBER in upper-case hex, zero-padded to DIGITS.
function(_makeasound_hex number digits out_var)
    math(EXPR hex "${number}" OUTPUT_FORMAT HEXADECIMAL)
    string(SUBSTRING "${hex}" 2 -1 hex)
    string(TOUPPER "${hex}" hex)
    string(LENGTH "${hex}" length)

    while (length LESS digits)
        string(PREPEND hex "0")
        math(EXPR length "${length} + 1")
    endwhile ()

    set(${out_var} "${hex}" PARENT_SCOPE)
endfunction()

# VALUE's code points, in decimal, decoded from its UTF-8: U+FFFD for a malformed
# byte, a truncated sequence, a surrogate or anything past U+10FFFF, so every one
# is a character a UTF-16 or C++ escape can name. What _makeasound_rc_string and
# the tests' C++ literals (Tests/VersionInfo/CppLiteral.cmake) escape.
function(_makeasound_utf8_code_points value out_var)
    string(HEX "${value}" hex)
    string(LENGTH "${hex}" length)
    set(result "")
    set(at 0)

    while (at LESS length)
        string(SUBSTRING "${hex}" ${at} 2 byte)
        math(EXPR byte "0x${byte}")
        math(EXPR at "${at} + 2")

        if (byte LESS 128)
            list(APPEND result ${byte})
            continue()
        endif ()

        # The lead byte: how many continuation bytes follow, and its payload.
        if (byte GREATER_EQUAL 248 OR byte LESS 192)
            set(more 0)
            set(code 65533)
        elseif (byte GREATER_EQUAL 240)
            set(more 3)
            math(EXPR code "${byte} & 7")
        elseif (byte GREATER_EQUAL 224)
            set(more 2)
            math(EXPR code "${byte} & 15")
        else ()
            set(more 1)
            math(EXPR code "${byte} & 31")
        endif ()

        while (more GREATER 0)
            set(next 0)

            if (at LESS length)
                string(SUBSTRING "${hex}" ${at} 2 next)
                math(EXPR next "0x${next}")
            endif ()

            # Truncated, or not a continuation byte: left for the next character.
            if (next LESS 128 OR next GREATER_EQUAL 192)
                set(code 65533)
                break()
            endif ()

            math(EXPR code "(${code} << 6) | (${next} & 63)")
            math(EXPR at "${at} + 2")
            math(EXPR more "${more} - 1")
        endwhile ()

        if (code GREATER 1114111 OR (code GREATER_EQUAL 55296 AND code LESS 57344))
            set(code 65533)
        endif ()

        list(APPEND result ${code})
    endwhile ()

    set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

# Writes PATH, an .rc holding a DLL's VERSIONINFO (id 1; ids are per type), all
# ASCII, its strings wide (_makeasound_rc_string), so no RC compiler needs to be
# told a code page. Rewritten only when its content changes, so a reconfigure
# relinks nothing. Needs no target, so the tests run it in script mode too.
function(_makeasound_write_version_rc path)
    cmake_parse_arguments(PARSE_ARGV 1 RC "" "VERSION;COMPANY;NAME;FILENAME" "")
    _makeasound_windows_version_fields("${RC_VERSION}" numeric_version)

    foreach (field IN ITEMS VERSION COMPANY NAME FILENAME)
        _makeasound_rc_string("${RC_${field}}" rc_${field})
    endforeach ()

    file(CONFIGURE OUTPUT "${path}" @ONLY CONTENT [==[
1 VERSIONINFO
FILEVERSION @numeric_version@
PRODUCTVERSION @numeric_version@
FILEFLAGSMASK 0x3fL
FILEFLAGS 0x0L
FILEOS 0x40004L
FILETYPE 0x2L
FILESUBTYPE 0x0L
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "040904b0"
        BEGIN
            VALUE "CompanyName", L"@rc_COMPANY@"
            VALUE "FileDescription", L"@rc_NAME@"
            VALUE "FileVersion", L"@rc_VERSION@"
            VALUE "InternalName", L"@rc_NAME@"
            VALUE "OriginalFilename", L"@rc_FILENAME@"
            VALUE "ProductName", L"@rc_NAME@"
            VALUE "ProductVersion", L"@rc_VERSION@"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x409, 1200
    END
END
]==])
endfunction()

# Gives TARGET, a plug-in binary on Windows named <OUTPUT_NAME><SUFFIX>, the
# VERSIONINFO resource an installer reads its version from, from the caller's
# ARG_VERSION, ARG_COMPANY and ARG_OUTPUT_NAME. Windows only; the format helpers
# call it from their Windows branch.
function(_makeasound_add_version_resource target suffix)
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/${target}-version.rc")
    _makeasound_write_version_rc("${rc}"
            VERSION "${ARG_VERSION}"
            COMPANY "${ARG_COMPANY}"
            NAME "${ARG_OUTPUT_NAME}"
            FILENAME "${ARG_OUTPUT_NAME}${suffix}")
    target_sources(${target} PRIVATE "${rc}")
endfunction()

# The last steps of a macOS plug-in bundle's build: the COMMANDS (which may write
# its Info.plist), the PLIST copied in, PkgInfo, then an ad-hoc signature over
# all of them.
function(_makeasound_seal_mac_bundle target bundle pkginfo)
    cmake_parse_arguments(PARSE_ARGV 3 SEAL "" "PLIST" "COMMANDS")
    set(commands ${SEAL_COMMANDS})

    if (SEAL_PLIST)
        list(APPEND commands COMMAND ${CMAKE_COMMAND} -E copy "${SEAL_PLIST}"
                "${bundle}/Contents/Info.plist")
    endif ()

    add_custom_command(TARGET ${target} POST_BUILD
            ${commands}
            COMMAND ${CMAKE_COMMAND} -E copy "${pkginfo}" "${bundle}/Contents/PkgInfo"
            COMMAND codesign --force --sign - "${bundle}"
            VERBATIM)
endfunction()

# <Name>-VST3: the module, the SDK's platform entry and our GetPluginFactory, laid
# out as the VST3 bundle every host scans for. Reads the caller's ARG_* variables.
function(_makeasound_add_vst3 name)
    # Every bundle in one folder, to hand a validator such as Stressor as a whole.
    set(bundle_dir "${ARG_BUNDLE_DIRECTORY}/VST3")
    set(bundle "${bundle_dir}/${ARG_OUTPUT_NAME}.vst3")

    set(target ${name}-VST3)
    _makeasound_add_format_module(${name} VST3 "${bundle}")

    if (APPLE)
        get_target_property(plist MakeASoundVST3 MAKEASOUND_VST3_PLIST)
        get_target_property(pkginfo MakeASoundVST3 MAKEASOUND_VST3_PKGINFO)
        get_target_property(exports vst3sdk MAKEASOUND_VST3_SDK_EXPORTS)

        # One identifier per format: the macOS Installer resolves a package's
        # components by bundle id, so the VST3 and the AU must not share one.
        set_target_properties(${target} PROPERTIES
                BUNDLE TRUE
                BUNDLE_EXTENSION vst3
                LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle_dir}>"
                MACOSX_BUNDLE_INFO_PLIST "${plist}"
                MACOSX_BUNDLE_BUNDLE_NAME "${ARG_OUTPUT_NAME}"
                MACOSX_BUNDLE_GUI_IDENTIFIER "${ARG_VST3_BUNDLE_ID}"
                MACOSX_BUNDLE_BUNDLE_VERSION "${ARG_VERSION}"
                MACOSX_BUNDLE_SHORT_VERSION_STRING "${ARG_VERSION}"
                MACOSX_BUNDLE_COPYRIGHT "${ARG_COMPANY}")

        # The SDK's list is exactly GetPluginFactory, bundleEntry and bundleExit,
        # so nothing else can coalesce with a host's or a sibling plugin's copy.
        _makeasound_export_list(${target} "${exports}")
        _makeasound_seal_mac_bundle(${target} "${bundle}" "${pkginfo}")

        set(install_dir "$ENV{HOME}/Library/Audio/Plug-Ins/VST3")
    elseif (WIN32)
        _makeasound_windows_arch(arch)

        if (NOT arch)
            message(FATAL_ERROR "${target}: unknown Windows architecture "
                    "'${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}' ('${CMAKE_SYSTEM_PROCESSOR}')")
        endif ()

        # Only SMTG_EXPORT_SYMBOL functions leave a DLL, so there is no export list.
        set_target_properties(${target} PROPERTIES
                SUFFIX .vst3
                LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}/Contents/${arch}-win>")
        _makeasound_add_version_resource(${target} .vst3)

        file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/Programs/Common/VST3" install_dir)
    else ()
        get_target_property(exports MakeASoundVST3 MAKEASOUND_VST3_LINUX_EXPORTS)

        set_target_properties(${target} PROPERTIES
                SUFFIX .so
                LIBRARY_OUTPUT_DIRECTORY
                "$<1:${bundle}/Contents/${CMAKE_SYSTEM_PROCESSOR}-linux>")

        # local: * binds the module's own MakeASound, eacp and Miro internally.
        _makeasound_export_list(${target} "${exports}")

        set(install_dir "$ENV{HOME}/.vst3")
    endif ()

    _makeasound_install_bundle(${target} "${bundle}" "${install_dir}")
endfunction()

# <Name>-CLAP: the module and our clap_entry, exported alone. On macOS a .clap
# bundle laid out by hand, as the .component is, with its plist configured here
# (a CLAP host reads identity from the factory, never the plist), PkgInfo and an
# ad-hoc signature over both; on Windows and Linux the shared library itself,
# named <OUTPUT_NAME>.clap. Reads the caller's ARG_* variables.
function(_makeasound_add_clap name)
    get_target_property(clap_module_id MakeASoundCLAP MAKEASOUND_CLAP_MODULE_ID)

    set(bundle_dir "${ARG_BUNDLE_DIRECTORY}/CLAP")
    set(bundle "${bundle_dir}/${ARG_OUTPUT_NAME}.clap")

    set(target ${name}-CLAP)
    _makeasound_add_format_module(${name} CLAP "${bundle}" SOURCES "${clap_module_id}")

    # The plugin ids' base, which ModuleId.cpp returns: identity a host stores, so
    # BUNDLE_ID's whatever CLAP_BUNDLE_ID makes the bundle's identifier.
    target_compile_definitions(${target} PRIVATE
            MAKEASOUND_CLAP_BUNDLE_ID="${ARG_BUNDLE_ID}")

    if (APPLE)
        get_target_property(clap_exports MakeASoundCLAP MAKEASOUND_CLAP_MAC_EXPORTS)
        get_target_property(clap_plist MakeASoundCLAP MAKEASOUND_CLAP_PLIST)
        get_target_property(clap_pkginfo MakeASoundCLAP MAKEASOUND_CLAP_PKGINFO)

        set_target_properties(${target} PROPERTIES
                SUFFIX ""
                LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}/Contents/MacOS>")

        # clap_entry alone leaves the image, so nothing else can coalesce with
        # the copy another plugin in the same host process carries.
        _makeasound_export_list(${target} "${clap_exports}")

        _makeasound_configure_bundle_plist(${target} "${clap_plist}" CLAP
                "${ARG_CLAP_BUNDLE_ID}" plist)
        _makeasound_seal_mac_bundle(${target} "${bundle}" "${clap_pkginfo}"
                PLIST "${plist}")

        set(install_dir "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP")
    elseif (WIN32)
        # Only CLAP_EXPORT symbols leave a DLL, so there is no export list.
        set_target_properties(${target} PROPERTIES
                SUFFIX .clap
                LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle_dir}>")
        _makeasound_add_version_resource(${target} .clap)

        file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/Programs/Common/CLAP" install_dir)
    else ()
        get_target_property(clap_exports MakeASoundCLAP MAKEASOUND_CLAP_LINUX_EXPORTS)

        set_target_properties(${target} PROPERTIES
                SUFFIX .clap
                LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle_dir}>")

        # local: * binds the module's own MakeASound, eacp and Miro internally.
        _makeasound_export_list(${target} "${clap_exports}")

        set(install_dir "$ENV{HOME}/.clap")
    endif ()

    _makeasound_install_bundle(${target} "${bundle}" "${install_dir}")
endfunction()

# <Name>-AU: the module, our MakeASoundAUFactory and MakeASoundAUWritePlist and the
# view classes named for this bundle, laid out as the .component bundle macOS
# scans. After the link MakeASoundAUPlistGen loads the module and has it write the
# Info.plist its AudioComponents come from. Reads the caller's ARG_* variables.
function(_makeasound_add_au name)
    get_target_property(au_exports MakeASoundAU MAKEASOUND_AU_EXPORTS)
    get_target_property(au_pkginfo MakeASoundAU MAKEASOUND_AU_PKGINFO)
    get_target_property(au_view_source MakeASoundAU MAKEASOUND_AU_VIEW_SOURCE)
    get_target_property(au_view_libraries MakeASoundAU MAKEASOUND_AU_VIEW_LIBRARIES)

    set(bundle_dir "${ARG_BUNDLE_DIRECTORY}/AU")
    set(bundle "${bundle_dir}/${ARG_OUTPUT_NAME}.component")

    set(target ${name}-AU)
    _makeasound_add_format_module(${name} AU "${bundle}"
            SOURCES "${au_view_source}" LIBRARIES ${au_view_libraries})

    # The Objective-C runtime is one per process, so two components defining one
    # class name would share whichever loaded first.
    string(MAKE_C_IDENTIFIER "${ARG_BUNDLE_ID}_${ARG_VERSION}" view_id)
    target_compile_definitions(${target} PRIVATE
            MAKEASOUND_AU_VIEW_CLASS=MakeASoundAUView_${view_id})

    target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)

    # Laid out by hand rather than as a BUNDLE target: CMake rewrites a bundle's
    # Info.plist on every configure, which would undo the generated one below
    # until the next relink.
    set_target_properties(${target} PROPERTIES
            SUFFIX ""
            # The SDK's headers include <expected>, in the view's Objective-C++ too.
            OBJCXX_STANDARD 23
            LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}/Contents/MacOS>")

    # Only the factory and the plist writer leave the image, so nothing else can
    # coalesce with the copy another component in the same host process carries.
    _makeasound_export_list(${target} "${au_exports}")

    add_dependencies(${target} MakeASoundAUPlistGen)

    set(plist_options)

    if (ARG_HOSTS_PLUGINS)
        set(plist_options --hosts-plugins)
    endif ()

    _makeasound_seal_mac_bundle(${target} "${bundle}" "${au_pkginfo}" COMMANDS
            COMMAND $<TARGET_FILE:MakeASoundAUPlistGen> "$<TARGET_FILE:${target}>"
                    "${ARG_OUTPUT_NAME}" "${ARG_AU_BUNDLE_ID}"
                    "${ARG_OUTPUT_NAME}" "${bundle}/Contents/Info.plist"
                    ${plist_options})

    _makeasound_install_bundle(${target} "${bundle}"
            "$ENV{HOME}/Library/Audio/Plug-Ins/Components")
endfunction()

# The simulator or a device, from the sysroot the iOS tree was configured with:
# iPhoneSimulator or iPhoneOS, the platform names a bundle's plist carries.
function(_makeasound_ios_platform out_var)
    if (CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        set(${out_var} iPhoneSimulator PARENT_SCOPE)
    else ()
        set(${out_var} iPhoneOS PARENT_SCOPE)
    endif ()
endfunction()

# An iOS bundle's packaging, the app's (APPL) or the extension's (XPC!), for both
# generators. Xcode writes the platform keys itself and signs: automatically with
# MAKEASOUND_IOS_TEAM, otherwise ad hoc, and a device build without a team not at
# all. Under Ninja the plist states the platform, the minimum OS and the device
# families, which a bundle laid out by hand has nobody else to write, and the
# bundle is signed ad hoc after the build for the simulator only: a device needs a
# real identity, which is Xcode's job, so a device build stays unsigned. An
# extension's keys are added to its generated plist by _makeasound_add_auv3. The
# families are the caller's ARG_IOS_DEVICE_FAMILY.
function(_makeasound_ios_bundle target type)
    if (CMAKE_GENERATOR STREQUAL "Xcode")
        string(JOIN "," families ${ARG_IOS_DEVICE_FAMILY})
        set_target_properties(${target} PROPERTIES
                XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "${families}")

        if (MAKEASOUND_IOS_TEAM)
            set_target_properties(${target} PROPERTIES
                    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${MAKEASOUND_IOS_TEAM}"
                    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
                    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development")
        else ()
            set_target_properties(${target} PROPERTIES
                    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Manual
                    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
                    XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED NO
                    "XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED[sdk=iphoneos*]" NO)
        endif ()

        return()
    endif ()

    if (type STREQUAL "APPL")
        _makeasound_ios_platform(platform)
        list(TRANSFORM ARG_IOS_DEVICE_FAMILY
                REPLACE "(.+)" "<integer>\\1</integer>" OUTPUT_VARIABLE families)
        string(JOIN "" families ${families})
        set(xml "\t<key>CFBundleSupportedPlatforms</key>\n"
                "\t<array><string>${platform}</string></array>\n"
                "\t<key>UIDeviceFamily</key>\n"
                "\t<array>${families}</array>\n")

        if (CMAKE_OSX_DEPLOYMENT_TARGET)
            list(APPEND xml "\t<key>MinimumOSVersion</key>\n"
                    "\t<string>${CMAKE_OSX_DEPLOYMENT_TARGET}</string>\n")
        endif ()

        string(JOIN "" xml ${xml})
        eacp_append_plist_xml(${target} "${xml}")
    endif ()

    if (CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        add_custom_command(TARGET ${target} POST_BUILD
                COMMAND codesign --force --sign - --timestamp=none
                        "$<TARGET_BUNDLE_DIR:${target}>"
                VERBATIM)
    endif ()
endfunction()

# <Name>-AUv3: the app extension, its executable a stub over NSExtensionMain beside
# the module's AudioUnit.mm and view controller, compiled with this bundle's class
# suffix, and the core linked again. Its plist is written by <Name>-Describe from
# the host sub-build before it links. <app> is the Standalone target that carries
# it, this plugin's own or AUV3_APP's. Reads the caller's ARG_* variables.
function(_makeasound_add_auv3 name app)
    get_target_property(auv3_main MakeASoundAUv3 MAKEASOUND_AUV3_MAIN)
    get_target_property(auv3_sources MakeASoundAUv3 MAKEASOUND_AUV3_SOURCES)
    get_target_property(auv3_view_libraries MakeASoundAUv3 MAKEASOUND_AUV3_VIEW_LIBRARIES)
    get_target_property(auv3_has_view MakeASoundAUv3 MAKEASOUND_AUV3_HAS_VIEW)
    get_target_property(auv3_principal MakeASoundAUv3 MAKEASOUND_AUV3_PRINCIPAL_CLASS)

    set(target ${name}-AUv3)

    add_executable(${target} "${auv3_main}" ${auv3_sources})
    # The format first, as for the others: the core defines describeModule().
    target_link_libraries(${target} PRIVATE
            MakeASoundAUv3 ${name} ${auv3_view_libraries})

    # The Objective-C runtime is one per process, and a host may load two of our
    # extensions into one, so every class is named for this bundle, as the AU
    # view's are.
    string(MAKE_C_IDENTIFIER "${ARG_BUNDLE_ID}_${ARG_VERSION}" suffix)
    target_compile_definitions(${target} PRIVATE MAKEASOUND_AUV3_CLASS_SUFFIX=${suffix})

    # An app extension may call only extension-safe API, checked at compile and
    # link time.
    target_compile_options(${target} PRIVATE -fapplication-extension
            $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_options(${target} PRIVATE -fapplication-extension)

    set_target_properties(${target} PROPERTIES
            FOLDER "${ARG_FOLDER}"
            OUTPUT_NAME "${ARG_OUTPUT_NAME}"
            INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

    if (auv3_has_view)
        set(has_view 1)
    else ()
        set(has_view 0)
    endif ()

    _makeasound_describe_tool(${name} tool)
    set(plist "${CMAKE_CURRENT_BINARY_DIR}/${target}-Info.plist")
    # An extension's version must be its app's, so VERSION replaces the module's.
    set(commands COMMAND "${tool}" "${ARG_OUTPUT_NAME}" "${ARG_AUV3_BUNDLE_ID}"
            "${ARG_OUTPUT_NAME}" "${auv3_principal}_${suffix}" ${has_view} "${plist}"
            COMMAND plutil -replace CFBundleVersion -string "${ARG_VERSION}" "${plist}"
            COMMAND plutil -replace CFBundleShortVersionString -string "${ARG_VERSION}"
                    "${plist}")

    # The platform keys writeAppExtensionPlist leaves to the packaging; Xcode
    # writes its own and must not find them in the template.
    if (NOT CMAKE_GENERATOR STREQUAL "Xcode")
        _makeasound_ios_platform(platform)
        string(JOIN "," families ${ARG_IOS_DEVICE_FAMILY})
        list(APPEND commands
                COMMAND plutil -insert CFBundleSupportedPlatforms
                        -json "[\"${platform}\"]" "${plist}"
                COMMAND plutil -insert UIDeviceFamily -json "[${families}]" "${plist}")

        if (CMAKE_OSX_DEPLOYMENT_TARGET)
            list(APPEND commands COMMAND plutil -insert MinimumOSVersion
                    -string "${CMAKE_OSX_DEPLOYMENT_TARGET}" "${plist}")
        endif ()
    endif ()

    add_custom_command(OUTPUT "${plist}"
            ${commands}
            DEPENDS "${tool}" MakeASoundDescribeBuild
            COMMENT "Writing the Info.plist of ${ARG_OUTPUT_NAME}.appex"
            VERBATIM)
    add_custom_target(${target}-Plist DEPENDS "${plist}")
    set_target_properties(${target}-Plist PROPERTIES FOLDER "${ARG_FOLDER}")
    add_dependencies(${target} ${target}-Plist)

    # The extension before the app, under either generator: Xcode's embedding
    # copies the product but does not build it.
    add_dependencies(${app} ${target})

    if (CMAKE_GENERATOR STREQUAL "Xcode")
        # The plist is Xcode's to process (it adds the platform keys); the app
        # embeds the extension, and Xcode signs the extension before the app.
        set_target_properties(${target} PROPERTIES
                MACOSX_BUNDLE TRUE
                BUNDLE_EXTENSION appex
                XCODE_PRODUCT_TYPE com.apple.product-type.app-extension
                XCODE_ATTRIBUTE_INFOPLIST_FILE "${plist}"
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${ARG_AUV3_BUNDLE_ID}"
                XCODE_ATTRIBUTE_APPLICATION_EXTENSION_API_ONLY YES
                # Xcode drops the per-language -fobjc-arc above.
                XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
                XCODE_ATTRIBUTE_SKIP_INSTALL YES)
        _makeasound_ios_bundle(${target} XPC!)
        # Appended: an app may carry another plugin's extension too (AUV3_APP).
        set_property(TARGET ${app} APPEND PROPERTY XCODE_EMBED_APP_EXTENSIONS ${target})
        return()
    endif ()

    # Laid out by hand inside the app's bundle, as the .component is: CMake would
    # wrap a MACOSX_BUNDLE executable in an .app of its own. $<1:...> keeps a
    # multi-config generator from appending a per-config folder. The app is named
    # and placed by its own call, which may be another plugin's (AUV3_APP).
    get_target_property(app_dir ${app} RUNTIME_OUTPUT_DIRECTORY)

    if (NOT app_dir)
        get_target_property(app_dir ${app} BINARY_DIR)
    endif ()

    get_target_property(app_name ${app} OUTPUT_NAME)
    set(app_bundle "${app_dir}/${app_name}.app")
    set(appex "${app_bundle}/PlugIns/${ARG_OUTPUT_NAME}.appex")

    set_target_properties(${target} PROPERTIES
            MACOSX_BUNDLE FALSE
            RUNTIME_OUTPUT_DIRECTORY "$<1:${appex}>"
            MAKEASOUND_AUV3_BUNDLE "${appex}")

    # A new plist relinks the extension, so the copy and the signature follow it.
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${plist}")

    # The app signs itself after it links, over the extension inside it; the
    # extension, built first, signs itself and then re-signs an app already built,
    # whose seal names the extension's signature.
    set(post COMMAND ${CMAKE_COMMAND} -E copy "${plist}" "${appex}/Info.plist")

    if (CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        list(APPEND post
                COMMAND codesign --force --sign - --timestamp=none "${appex}"
                COMMAND ${CMAKE_COMMAND} -D "BUNDLE=${app_bundle}"
                        -D "EXECUTABLE=${app_name}"
                        -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/SignBuiltBundle.cmake")
    endif ()

    add_custom_command(TARGET ${target} POST_BUILD ${post} VERBATIM)
endfunction()

# The path of <Name>-Describe in the host sub-build, which the first call schedules
# for the end of the top-level configure, when every plugin and every CPM package
# is known.
function(_makeasound_describe_tool name out_var)
    set_property(GLOBAL APPEND PROPERTY MAKEASOUND_DESCRIBE_PLUGINS ${name})
    get_property(scheduled GLOBAL PROPERTY MAKEASOUND_DESCRIBE_SCHEDULED)

    if (NOT scheduled)
        set_property(GLOBAL PROPERTY MAKEASOUND_DESCRIBE_SCHEDULED TRUE)
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}"
                CALL _makeasound_add_describe_build)
    endif ()

    set(${out_var} "${CMAKE_BINARY_DIR}/MakeASoundDescribe/Describe/${name}-Describe"
            PARENT_SCOPE)
endfunction()

# MakeASoundDescribeBuild: this top-level project again, configured for the build
# machine with MAKEASOUND_DESCRIBE_BUILD on and every CPM package pointed at the
# source this tree already has, building each <Name>-Describe. Its steps run with
# the iOS SDK's environment cleared, since an Xcode build exports SDKROOT and the
# deployment target to every script, and clang and xcrun both read them.
function(_makeasound_add_describe_build)
    include(ExternalProject)

    get_property(plugins GLOBAL PROPERTY MAKEASOUND_DESCRIBE_PLUGINS)
    set(binary "${CMAKE_BINARY_DIR}/MakeASoundDescribe")
    set(targets "")
    set(tools "")

    foreach (plugin IN LISTS plugins)
        list(APPEND targets ${plugin}-Describe)
        list(APPEND tools "${binary}/Describe/${plugin}-Describe")
    endforeach ()

    if (CMAKE_GENERATOR MATCHES "Ninja")
        set(generator Ninja)
        set(make_program "${CMAKE_MAKE_PROGRAM}")
    else ()
        find_program(MAKEASOUND_NINJA ninja)

        if (MAKEASOUND_NINJA)
            set(generator Ninja)
            set(make_program "${MAKEASOUND_NINJA}")
        else ()
            set(generator "Unix Makefiles")
            set(make_program "")
        endif ()
    endif ()

    set(args -G "${generator}"
            -DCMAKE_BUILD_TYPE=Debug
            -DCMAKE_OSX_SYSROOT=macosx
            -DMAKEASOUND_DESCRIBE_BUILD=ON
            -DMAKEASOUND_BUILD_PLUGIN=ON
            -DMAKEASOUND_BUILD_APPS=OFF
            -DMAKEASOUND_BUILD_TESTS=OFF
            -DMAKEASOUND_INSTALL_PLUGINS=OFF)

    if (make_program)
        list(APPEND args "-DCMAKE_MAKE_PROGRAM=${make_program}")
    endif ()

    # The compiler launchers too, so a tree compiled through ccache compiles its
    # host build through it as well.
    foreach (option MAKEASOUND_BUILD_EXAMPLES MAKEASOUND_BUILD_FLAC
            MAKEASOUND_UNITY_BUILD MAKEASOUND_UNITY_BUILD_TESTS MAKEASOUND_CI_BUILD
            CMAKE_C_COMPILER_LAUNCHER CMAKE_CXX_COMPILER_LAUNCHER
            CMAKE_OBJCXX_COMPILER_LAUNCHER)
        if (DEFINED ${option})
            list(APPEND args "-D${option}=${${option}}")
        endif ()
    endforeach ()

    if (CPM_SOURCE_CACHE)
        list(APPEND args "-DCPM_SOURCE_CACHE=${CPM_SOURCE_CACHE}")
    endif ()

    # Every package this tree has, the ones only its tests fetch included, so
    # those go unused there.
    list(APPEND args --no-warn-unused-cli)

    foreach (package IN LISTS CPM_PACKAGES)
        set(source "${CPM_PACKAGE_${package}_SOURCE_DIR}")

        if (source AND EXISTS "${source}")
            list(APPEND args "-DCPM_${package}_SOURCE=${source}")
        endif ()
    endforeach ()

    list(APPEND args ${MAKEASOUND_DESCRIBE_CMAKE_ARGS})

    set(env ${CMAKE_COMMAND} -E env --unset=SDKROOT --unset=IPHONEOS_DEPLOYMENT_TARGET
            --unset=MACOSX_DEPLOYMENT_TARGET)

    ExternalProject_Add(MakeASoundDescribeBuild
            SOURCE_DIR "${CMAKE_SOURCE_DIR}"
            BINARY_DIR "${binary}"
            PREFIX "${binary}-prefix"
            DOWNLOAD_COMMAND ""
            UPDATE_COMMAND ""
            CONFIGURE_COMMAND ${env} ${CMAKE_COMMAND} -S <SOURCE_DIR> -B <BINARY_DIR>
                    ${args}
            BUILD_COMMAND ${env} ${CMAKE_COMMAND} --build <BINARY_DIR> --target ${targets}
            BUILD_ALWAYS TRUE
            BUILD_BYPRODUCTS ${tools}
            INSTALL_COMMAND ""
            TEST_COMMAND ""
            USES_TERMINAL_CONFIGURE TRUE
            USES_TERMINAL_BUILD TRUE)

    set_target_properties(MakeASoundDescribeBuild PROPERTIES FOLDER Tools)
endfunction()

# <Name>-Describe, in the host sub-build: MakeASoundAUDescribe's DescribeMain.cpp
# and the plugin's core, written into one folder the iOS tree knows.
function(_makeasound_add_describe name)
    get_target_property(describe_main MakeASoundAUDescribe MAKEASOUND_AU_DESCRIBE_MAIN)

    set(target ${name}-Describe)
    add_executable(${target} "${describe_main}")
    target_link_libraries(${target} PRIVATE MakeASoundAUDescribe ${name})
    set_target_properties(${target} PROPERTIES
            FOLDER "${ARG_FOLDER}"
            MACOSX_BUNDLE FALSE
            RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/Describe>")
endfunction()

# <Name>-AAX: the module, our GetEffectDescriptions with the SDK's ACF glue and its
# exports, laid out as the .aaxplugin bundle Pro Tools scans: on macOS the bundle
# with its plist, PkgInfo and signature, on Windows the DLL in Contents/x64. AAX
# hosts read identity from GetEffectDescriptions, so the plist is configured here
# rather than generated after the link. Reads the caller's ARG_* variables.
function(_makeasound_add_aax name)
    get_target_property(aax_module_id MakeASoundAAX MAKEASOUND_AAX_MODULE_ID)

    set(bundle "${ARG_BUNDLE_DIRECTORY}/AAX/${ARG_OUTPUT_NAME}.aaxplugin")

    # Laid out by hand, as the .component is.
    set(target ${name}-AAX)
    _makeasound_add_format_module(${name} AAX "${bundle}" SOURCES "${aax_module_id}")

    # The effect ids' base, which ModuleId.cpp returns: identity Pro Tools stores,
    # so BUNDLE_ID's whatever AAX_BUNDLE_ID makes the bundle's identifier.
    target_compile_definitions(${target} PRIVATE
            MAKEASOUND_AAX_BUNDLE_ID="${ARG_BUNDLE_ID}"
            MAKEASOUND_AAX_PACKAGE_NAME="${ARG_OUTPUT_NAME}")

    if (APPLE)
        _makeasound_add_aax_macos(${name} ${target} "${bundle}")
    else ()
        _makeasound_add_aax_windows(${name} ${target} "${bundle}")
    endif ()
endfunction()

# The macOS half of <Name>-AAX: the image in Contents/MacOS, exactly the seven ACF
# entry points exported, the plist and PkgInfo beside it and a signature over all.
function(_makeasound_add_aax_macos name target bundle)
    get_target_property(aax_exports MakeASoundAAX MAKEASOUND_AAX_EXPORTS)
    get_target_property(aax_plist MakeASoundAAX MAKEASOUND_AAX_PLIST)
    get_target_property(aax_pkginfo MakeASoundAAX MAKEASOUND_AAX_PKGINFO)

    set_target_properties(${target} PROPERTIES
            SUFFIX ""
            LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}/Contents/MacOS>")

    _makeasound_export_list(${target} "${aax_exports}")

    # Pro Tools Developer loads an ad-hoc signed bundle; PACE signing re-signs.
    _makeasound_configure_bundle_plist(${target} "${aax_plist}" AAX
            "${ARG_AAX_BUNDLE_ID}" plist)
    _makeasound_seal_mac_bundle(${target} "${bundle}" "${aax_pkginfo}"
            PLIST "${plist}")

    if (ARG_AAX_WCGUID AND MAKEASOUND_PACE_SIGN_ID AND EXISTS "${MAKEASOUND_PACE_WRAPTOOL}")
        add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND}
                        -D "WRAPTOOL=${MAKEASOUND_PACE_WRAPTOOL}"
                        -D "ACCOUNT=${MAKEASOUND_PACE_ACCOUNT}"
                        -D "SIGN_ID=${MAKEASOUND_PACE_SIGN_ID}"
                        -D "WCGUID=${ARG_AAX_WCGUID}"
                        -D "BUNDLE=${bundle}"
                        -D "TIMEOUT=${MAKEASOUND_PACE_TIMEOUT}"
                        -D "REQUIRED=${MAKEASOUND_PACE_REQUIRED}"
                        -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/SignAAXBundle.cmake"
                VERBATIM)
    elseif (ARG_AAX_WCGUID)
        _makeasound_aax_not_pace_signed(${name} "needs wraptool and MAKEASOUND_PACE_SIGN_ID")
    endif ()

    _makeasound_install_bundle(${target} "${bundle}"
            "/Library/Application Support/Avid/Audio/Plug-Ins")
endfunction()

# A plugin with an AAX_WCGUID whose bundle cannot be PACE signed: a status line
# saying why, or under MAKEASOUND_PACE_REQUIRED a FATAL_ERROR.
function(_makeasound_aax_not_pace_signed name)
    string(CONCAT reason ${ARGN})

    if (MAKEASOUND_PACE_REQUIRED)
        message(FATAL_ERROR "${name}: AAX bundle cannot be PACE signed (${reason}), "
                "and MAKEASOUND_PACE_REQUIRED is on")
    endif ()

    message(STATUS "${name}: AAX bundle not PACE signed (${reason})")
endfunction()

# The Windows half of <Name>-AAX: the DLL, itself named <OUTPUT_NAME>.aaxplugin,
# in Contents/x64, with no plist or PkgInfo, and no signature but the one PACE's
# wraptool gives it. AAX_Exports.cpp marks the seven ACF entry points
# __declspec(dllexport) wherever __GNUC__ is undefined, which is cl and clang-cl
# alike, so no export list is needed.
function(_makeasound_add_aax_windows name target bundle)
    set_target_properties(${target} PROPERTIES
            SUFFIX .aaxplugin
            LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}/Contents/x64>")
    _makeasound_add_version_resource(${target} .aaxplugin)

    # Either Artifact Signing file named picks Artifact Signing, which then needs
    # both to exist: a missing one never falls back to the thumbprint.
    set(artifact_signing OFF)
    set(artifact_missing)

    if (MAKEASOUND_PACE_SIGNING_DLIB OR MAKEASOUND_PACE_SIGNING_METADATA)
        set(artifact_signing ON)

        foreach (file IN ITEMS DLIB METADATA)
            set(path "${MAKEASOUND_PACE_SIGNING_${file}}")

            if (NOT path)
                list(APPEND artifact_missing "MAKEASOUND_PACE_SIGNING_${file} is not set")
            elseif (NOT EXISTS "${path}")
                list(APPEND artifact_missing "MAKEASOUND_PACE_SIGNING_${file} ${path} does not exist")
            endif ()
        endforeach ()
    endif ()

    if (NOT ARG_AAX_WCGUID)
    elseif (artifact_missing)
        list(JOIN artifact_missing "; " missing)
        _makeasound_aax_not_pace_signed(${name} "Artifact Signing: ${missing}")
    elseif (EXISTS "${MAKEASOUND_PACE_WRAPTOOL}" AND EXISTS "${MAKEASOUND_PACE_SIGNTOOL}"
            AND (artifact_signing OR MAKEASOUND_PACE_SIGN_ID))
        set(signing_args)

        if (artifact_signing)
            list(APPEND signing_args
                    -D "SIGNING_DLIB=${MAKEASOUND_PACE_SIGNING_DLIB}"
                    -D "SIGNING_METADATA=${MAKEASOUND_PACE_SIGNING_METADATA}")
        else ()
            list(APPEND signing_args -D "SIGN_ID=${MAKEASOUND_PACE_SIGN_ID}")
        endif ()

        add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND}
                        -D "WRAPTOOL=${MAKEASOUND_PACE_WRAPTOOL}"
                        -D "ACCOUNT=${MAKEASOUND_PACE_ACCOUNT}"
                        -D "SIGNTOOL=${MAKEASOUND_PACE_SIGNTOOL}"
                        ${signing_args}
                        -D "WCGUID=${ARG_AAX_WCGUID}"
                        -D "BUNDLE=${bundle}"
                        -D "VERIFY=${bundle}/Contents/x64/${ARG_OUTPUT_NAME}.aaxplugin"
                        -D "TIMEOUT=${MAKEASOUND_PACE_TIMEOUT}"
                        -D "REQUIRED=${MAKEASOUND_PACE_REQUIRED}"
                        -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/SignAAXBundle.cmake"
                VERBATIM)
    else ()
        _makeasound_aax_not_pace_signed(${name} "needs wraptool, signtool, and either "
                "MAKEASOUND_PACE_SIGN_ID or both MAKEASOUND_PACE_SIGNING_DLIB and "
                "MAKEASOUND_PACE_SIGNING_METADATA")
    endif ()

    set(common_files "$ENV{CommonProgramFiles}")

    if (NOT common_files)
        set(common_files "C:/Program Files/Common Files")
    endif ()

    file(TO_CMAKE_PATH "${common_files}/Avid/Audio/Plug-Ins" install_dir)

    _makeasound_install_bundle(${target} "${bundle}" "${install_dir}")
endfunction()
