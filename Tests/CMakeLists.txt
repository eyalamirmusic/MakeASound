set(CMAKE_CXX_STANDARD 20)
set(CMAKE_FOLDER Tests)

find_package(NanoTest REQUIRED)

# MakeASoundCoreTests: MakeASoundCore linked into an executable on its own, built
# whether or not the device library is. The link proves no core TU needs a device
# symbol; the walk below proves nothing the core links brings a backend in.
function(_makeasound_check_core_links target)
    get_target_property(links ${target} LINK_LIBRARIES)
    get_target_property(interfaceLinks ${target} INTERFACE_LINK_LIBRARIES)

    foreach (link IN LISTS links interfaceLinks)
        if (link MATCHES "^(MakeASound|miniaudio|ALSA::ALSA|winmm)$"
                OR link MATCHES "CoreAudio|CoreMIDI|AudioToolbox|AVFoundation")
            message(FATAL_ERROR "MakeASoundCore links a device backend: ${link} "
                    "(through ${target})")
        endif ()

        if (TARGET ${link})
            get_target_property(aliased ${link} ALIASED_TARGET)

            if (aliased)
                set(link ${aliased})
            endif ()

            if (NOT link IN_LIST _makeasound_core_walked)
                list(APPEND _makeasound_core_walked ${link})
                set(_makeasound_core_walked ${_makeasound_core_walked} PARENT_SCOPE)
                _makeasound_check_core_links(${link})
                set(_makeasound_core_walked ${_makeasound_core_walked} PARENT_SCOPE)
            endif ()
        endif ()
    endforeach ()
endfunction()

_makeasound_check_core_links(MakeASoundCore)

# The test-side targets defined here, as unity builds under
# MAKEASOUND_UNITY_BUILD_TESTS (CI). Per target rather than CMAKE_UNITY_BUILD for
# the directory: the fixture plugins in HostFixtures/ and BundleIds/ are
# makeasound_add_plugin targets, which follow MAKEASOUND_UNITY_BUILD as every
# plugin does. Every file-local helper must be unique within its target.
function(_makeasound_test_unity target)
    set_target_properties(${target} PROPERTIES
            UNITY_BUILD ${MAKEASOUND_UNITY_BUILD_TESTS})
endfunction()

nano_add_executable(MakeASoundCoreTests
        SOURCES CoreTests.cpp
        TARGETS MakeASoundCore)
set_target_properties(MakeASoundCoreTests PROPERTIES
        INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
_makeasound_test_unity(MakeASoundCoreTests)

# MakeASoundFilesTests: the audio-file library over the core alone, so it builds and
# runs in a core-only build too.
nano_add_executable(MakeASoundFilesTests
        SOURCES FilesWavReaderTests.cpp FilesWavWriterTests.cpp
        FilesAiffReaderTests.cpp FilesStreamTests.cpp FilesHardeningTests.cpp
        FilesAllocationHook.cpp
        TARGETS MakeASoundFiles)
set_target_properties(MakeASoundFilesTests PROPERTIES
        INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
_makeasound_test_unity(MakeASoundFilesTests)

# MSamplerTests: the sample-playback library (MSampler) rendered offline, so it too
# runs in a core-only build. It shares the file suites' portable allocation watch
# (FilesAllocationHook.cpp), and pumps eacp's message loop to see samples freed
# on the message thread.
#
# Where the device library is built, MSamplerPlayer (the Mixer on an output
# device) is covered here too, by MSamplerPlayerTests.cpp; a core-only build
# leaves it out and the rest still runs.
if (TARGET MSampler)
    set(MSAMPLER_TEST_SOURCES MSamplerTests.cpp FilesAllocationHook.cpp)
    set(MSAMPLER_TEST_TARGETS MSampler eacp-core)

    if (TARGET MSamplerPlayer)
        list(APPEND MSAMPLER_TEST_SOURCES MSamplerPlayerTests.cpp)
        list(APPEND MSAMPLER_TEST_TARGETS MSamplerPlayer)
    endif ()

    nano_add_executable(MSamplerTests
            SOURCES ${MSAMPLER_TEST_SOURCES}
            TARGETS ${MSAMPLER_TEST_TARGETS})
    set_target_properties(MSamplerTests PROPERTIES
            INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    _makeasound_test_unity(MSamplerTests)
endif ()

# The main suite covers the device library, so a core-only build stops here.
if (NOT TARGET MakeASound)
    message(STATUS "MakeASoundTests skipped (needs MAKEASOUND_BUILD_DEVICES)")
    return()
endif ()

set(MAKEASOUND_TEST_SOURCES
        SPSCQueueTests.cpp
        BufferTests.cpp
        ProcessContextTests.cpp
        EngineTests.cpp
        DeviceInfoTests.cpp
        DeviceManagerTests.cpp
        VoiceProcessingTests.cpp
        MiniAudioNotificationTests.cpp
        MidiParserTests.cpp
        MidiFileTests.cpp
        MidiManagerTests.cpp
        NullMidiBackendTests.cpp
        RealtimeTests.cpp
        TestSynthTests.cpp)

# MiniAudioNotificationTests.cpp (and AllocationTests.cpp, below) drive the miniaudio
# backend behind DeviceManager's pimpl directly, so they include the backend's header
# and need miniaudio's. eacp-core, which the device library links privately, for
# the suites' threads, locks and sleeps, and to pump the message loop.
set(MAKEASOUND_TEST_TARGETS MakeASound MakeASoundDSP miniaudio eacp-core)

# A Debug assertion on Windows otherwise opens a dialog, which a CI runner never
# dismisses; this TU routes it to stderr and aborts, so a case fails instead.
if (WIN32)
    list(APPEND MAKEASOUND_TEST_SOURCES AssertReporting-Windows.cpp)

    # Out of unity: its WIN32_LEAN_AND_MEAN must not reach another file's windows.h.
    set_source_files_properties(AssertReporting-Windows.cpp PROPERTIES
            SKIP_UNITY_BUILD_INCLUSION ON)
endif ()

if (MAKEASOUND_BUILD_PLUGIN)
    list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundPlugin)
    list(APPEND MAKEASOUND_TEST_SOURCES
            ParameterTests.cpp
            IdPathTests.cpp
            StateTests.cpp
            PluginTests.cpp
            EditorTests.cpp
            JuceCompatTests.cpp
            JuceIdentityTests.cpp
            TamberPlugStateTests.cpp)

    # Every id a host stores, against the goldens in Identity/. Each format built
    # adds its own lines (IdentityManifest.h).
    list(APPEND MAKEASOUND_TEST_SOURCES IdentityManifest.cpp TamberPlugIdentityTests.cpp)
    set(MAKEASOUND_TEST_IDENTITY ON)

    list(APPEND MAKEASOUND_TEST_SOURCES RealtimeSwapTests.cpp)

    # The vendored VST3 SDK, plugin and host side, wherever it builds (not on
    # Android): compiled and linked here before any adapter or host needs it.
    if (TARGET vst3sdk)
        list(APPEND MAKEASOUND_TEST_SOURCES VST3SDKTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS vst3sdk vst3sdk-hosting)

        # The module loader, which vst3sdk-hosting has everywhere but iOS.
        if (NOT IOS)
            list(APPEND MAKEASOUND_TEST_SOURCES VST3SDKLoaderTests.cpp)
        endif ()
    endif ()

    # The generic editor and the resize grip, and the editor every format suite
    # can show in place of a plugin's own.
    if (TARGET MakeASoundPluginUI)
        list(APPEND MAKEASOUND_TEST_SOURCES PluginUITests.cpp TestEditor.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundPluginUI)
    endif ()

    # The standalone core, wherever the plugin core builds, and the default app's
    # window-tier pieces where the app was built.
    if (TARGET MakeASoundStandaloneCore)
        list(APPEND MAKEASOUND_TEST_SOURCES StandaloneTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundStandaloneCore)

        # An app that defines no describeModule() links the core.
        add_subdirectory(StandaloneLink)
    endif ()

    if (TARGET MakeASoundStandalone)
        list(APPEND MAKEASOUND_TEST_SOURCES StandaloneUITests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundStandalone)

        # The standalone's File menu on Linux, its items and their commands.
        if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
            list(APPEND MAKEASOUND_TEST_SOURCES StandaloneMenuTests-Linux.cpp)
        endif ()
    endif ()

    # The VST3 adapter hosted in-process, with the SDK's own queues and event lists.
    if (TARGET MakeASoundVST3)
        list(APPEND MAKEASOUND_TEST_SOURCES VST3Tests.cpp IdentityManifestVST3.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundVST3 vst3sdk-hosting)

        # A ViewRect is pixels on Windows, an unscaled view follows the DPI, and
        # an unhandled key is posted to the host's window.
        if (WIN32 AND TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
            list(APPEND MAKEASOUND_TEST_SOURCES VST3ViewTests-Windows.cpp)

            # Out of unity: its windows.h defines near/far/min/max for every file
            # after it in the batch.
            set_source_files_properties(VST3ViewTests-Windows.cpp PROPERTIES
                    SKIP_UNITY_BUILD_INCLUSION ON)
        endif ()
    endif ()

    # The CLAP adapter hosted in-process through its C API, and the module's entry
    # linked in, its bundle id the tests' own, so clap_entry serves
    # PluginTests.cpp's describeModule(). Out of unity: its definition is its own.
    if (TARGET MakeASoundCLAP)
        get_target_property(clap_module_id MakeASoundCLAP MAKEASOUND_CLAP_MODULE_ID)
        list(APPEND MAKEASOUND_TEST_SOURCES
                CLAPTests.cpp IdentityManifestCLAP.cpp "${clap_module_id}")
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundCLAPEntry MakeASoundCLAP)
        set_source_files_properties("${clap_module_id}" PROPERTIES
                COMPILE_DEFINITIONS MAKEASOUND_CLAP_BUNDLE_ID="com.makeasound.tests"
                SKIP_UNITY_BUILD_INCLUSION ON)

        # The gui, where the adapter has one (the same condition as its own),
        # and each platform's window API, scaling and native parent window: an
        # NSView, a hidden Win32 popup, an X11 window over xcb.
        if (TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
            if (APPLE)
                set(clap_gui_platform CLAPGuiTests-macOS.mm)
                set_source_files_properties(CLAPGuiTests-macOS.mm PROPERTIES
                        COMPILE_OPTIONS -fobjc-arc)
            elseif (WIN32)
                set(clap_gui_platform CLAPGuiTests-Windows.cpp)

                # Out of unity: its windows.h defines near/far/min/max for every
                # file after it in the batch.
                set_source_files_properties(CLAPGuiTests-Windows.cpp PROPERTIES
                        SKIP_UNITY_BUILD_INCLUSION ON)
            else ()
                set(clap_gui_platform CLAPGuiTests-Linux.cpp)
                find_package(PkgConfig REQUIRED)
                pkg_check_modules(MAKEASOUND_TEST_XCB REQUIRED IMPORTED_TARGET xcb)
                list(APPEND MAKEASOUND_TEST_TARGETS PkgConfig::MAKEASOUND_TEST_XCB)
            endif ()

            list(APPEND MAKEASOUND_TEST_SOURCES CLAPGuiTests.cpp ${clap_gui_platform})
            list(APPEND MAKEASOUND_TEST_TARGETS eacp-graphics)
        endif ()
    endif ()

    # The AU adapter hosted in-process through AudioToolbox's C API. The suites
    # stay C++20 and include no adapter header; the module's entry point and view,
    # which include the C++23 SDK, build into a test-only archive that links the
    # format privately, so its standard does not reach the suites.
    if (TARGET MakeASoundAU)
        get_target_property(au_view_source MakeASoundAU MAKEASOUND_AU_VIEW_SOURCE)
        get_target_property(au_view_libraries MakeASoundAU MAKEASOUND_AU_VIEW_LIBRARIES)

        # AUTestPortFactory.cpp: the factory over JucePort.h's JUCE-scheme
        # descriptions, an adapter of the module's built over a description of
        # the tests' own. AUTestPluginAccess.cpp: the plugin behind a unit, asked
        # of its adapter.
        add_library(MakeASoundAUTestModule STATIC
                "${au_view_source}" AUTestPortFactory.cpp AUTestPluginAccess.cpp)
        target_link_libraries(MakeASoundAUTestModule PRIVATE
                MakeASoundAUEntry MakeASoundAU ${au_view_libraries})
        target_compile_definitions(MakeASoundAUTestModule PRIVATE
                MAKEASOUND_AU_VIEW_CLASS=MakeASoundAUView_MakeASoundTests)
        target_compile_options(MakeASoundAUTestModule PRIVATE
                $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
        set_target_properties(MakeASoundAUTestModule PROPERTIES
                OBJCXX_STANDARD 23
                INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        _makeasound_test_unity(MakeASoundAUTestModule)

        list(APPEND MAKEASOUND_TEST_SOURCES AUTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAUTestModule MakeASoundAUDescribe)

        # The view's size policy and placement, opened through its factory class.
        if (au_view_source MATCHES "CocoaUI\\.mm$")
            set(MAKEASOUND_TEST_AU_VIEW ON)
            list(APPEND MAKEASOUND_TEST_SOURCES AUViewTests.mm)
            set_source_files_properties(AUViewTests.mm PROPERTIES
                    COMPILE_OPTIONS -fobjc-arc)
        endif ()
    endif ()

    # Both AU plist forms, on every Apple platform.
    if (TARGET MakeASoundAUDescribe)
        list(APPEND MAKEASOUND_TEST_SOURCES AUPlistTests.cpp IdentityManifestAU.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAUDescribe)
    endif ()

    # The AUv3 adapter, its AUAudioUnit subclass registered in process, on macOS and
    # in the iOS simulator. The sources every module compiles build into the suite
    # under a class suffix of the tests' own; the instantiation option is the one
    # thing that differs per platform.
    if (TARGET MakeASoundAUv3)
        get_target_property(auv3_sources MakeASoundAUv3 MAKEASOUND_AUV3_SOURCES)
        get_target_property(auv3_view_libraries MakeASoundAUv3
                MAKEASOUND_AUV3_VIEW_LIBRARIES)
        get_target_property(auv3_has_view MakeASoundAUv3 MAKEASOUND_AUV3_HAS_VIEW)

        if (IOS)
            set(auv3_host AUv3TestHost-iOS.mm)
            set(auv3_view_host AUv3ViewTestHost-iOS.mm)
        else ()
            set(auv3_host AUv3TestHost-macOS.mm)
            set(auv3_view_host AUv3ViewTestHost-macOS.mm)
        endif ()

        set(MAKEASOUND_TEST_AUV3_SOURCES AUv3Tests.mm ${auv3_host} ${auv3_sources})

        # The view controller, the extension's principal class, over the
        # platform's view framework.
        if (auv3_has_view)
            list(APPEND MAKEASOUND_TEST_AUV3_SOURCES
                    AUv3ViewTests.mm ${auv3_view_host})
        endif ()

        # The AUv3's saved state restored by the v2 component, where both exist.
        if (TARGET MakeASoundAU)
            list(APPEND MAKEASOUND_TEST_AUV3_SOURCES AUStateInteropTests.mm)
        endif ()

        list(APPEND MAKEASOUND_TEST_SOURCES ${MAKEASOUND_TEST_AUV3_SOURCES})
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAUv3 ${auv3_view_libraries})
    endif ()

    # The AAX adapter hosted in-process over fakes of the SDK's host interfaces.
    if (TARGET MakeASoundAAX)
        list(APPEND MAKEASOUND_TEST_SOURCES AAXTests.cpp IdentityManifestAAX.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAAX)
    endif ()

    # The AAX view over a fake view container, where the view is built.
    if (TARGET MakeASoundAAX AND TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
        list(APPEND MAKEASOUND_TEST_SOURCES AAXViewTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAAX)
    endif ()

    # Hosting third-party plugins: the scan pipeline and the cache. The test binary
    # links the library directly rather than through makeasound_enable_hosting,
    # whose sealed exports would hide the allocation suites' operator new from the
    # system libraries.
    if (TARGET MakeASoundHosting)
        # The example apps' worker protocol, which the scan suites speak; Apps/ is
        # not always configured.
        if (NOT TARGET MakeASoundScanProtocol)
            add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../Apps/ScanProtocol
                    ${CMAKE_CURRENT_BINARY_DIR}/ScanProtocol)
        endif ()

        list(APPEND MAKEASOUND_TEST_SOURCES
                HostingCacheTests.cpp HostingJuceCompatTests.cpp HostingScanTests.cpp
                HostingVST3StringsTests.cpp HostingWorkerPoolTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundHosting MakeASoundScanProtocol)

        # The spellings of one Windows path that the cache must treat as one, and
        # elsewhere the texts it must keep apart.
        if (WIN32)
            list(APPEND MAKEASOUND_TEST_SOURCES HostingPathKeyTests-Windows.cpp)
        else ()
            list(APPEND MAKEASOUND_TEST_SOURCES HostingPathKeyTests-Default.cpp)
        endif ()

        # VST3_PATH, which only the Linux default folders read, and Unix-second
        # stamps from libstdc++'s file clock.
        if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
            list(APPEND MAKEASOUND_TEST_SOURCES
                    HostingVST3FoldersTests-Linux.cpp HostingStampTests-Linux.cpp)
        endif ()

        # A stand-in scan worker whose misbehaviour the command line picks
        # (crash, abort, hang, garbage, the old marker), for the scan suites, and
        # the streaming, faulting and spawning modes the worker pool's suite uses.
        add_executable(FakeScanWorker FakeScanWorker.cpp)
        makeasound_enable_hosting(FakeScanWorker)
        target_link_libraries(FakeScanWorker PRIVATE MakeASoundScanProtocol eacp-core)

        # Its abort, and the crash fixture's, must end the process rather than
        # open a dialog no CI runner dismisses; and its stdout is binary, so the
        # pool suite sees the bytes it prints.
        if (WIN32)
            target_sources(FakeScanWorker PRIVATE AssertReporting-Windows.cpp
                    BinaryStdout-Windows.cpp)
        endif ()
        set_makeasound_target_settings(FakeScanWorker)
        _makeasound_test_unity(FakeScanWorker)
        set(MAKEASOUND_TEST_FAKE_SCAN_WORKER ON)

        # Real VST3 modules to scan: the fixtures, built beside the suite.
        if (TARGET MakeASoundVST3)
            add_subdirectory(HostFixtures)
            list(APPEND MAKEASOUND_TEST_SOURCES HostingVST3ScanTests.cpp HostedVST3Tests.cpp
                    HostedAutomationTests.cpp HostedProgramsTests.cpp)
            set(MAKEASOUND_TEST_HOST_FIXTURES ON)

            # The same fixtures as CLAP modules, where the hosting library scans
            # CLAP (the clap headers are there) and the adapter builds them.
            if (TARGET MakeASoundCLAP AND TARGET clap)
                list(APPEND MAKEASOUND_TEST_SOURCES HostingCLAPScanTests.cpp
                        HostedCLAPTests.cpp HostedCLAPAutomationTests.cpp
                        HostedCLAPProgramsTests.cpp)
                set(MAKEASOUND_TEST_HOST_FIXTURES_CLAP ON)

                # clap.posix-fd-support, which the host offers on Linux only.
                if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
                    list(APPEND MAKEASOUND_TEST_SOURCES HostedCLAPTests-Linux.cpp)
                endif ()

                # Hosted CLAP editors, where the fixtures have GUIs: windowless
                # everywhere, and in a window on macOS (a plain NSView), Windows
                # (an eacp window) and Linux (an X11 window, with the VST3 editor
                # suite below).
                if (TARGET MakeASoundHostedEditor AND TARGET MakeASoundPluginUI)
                    list(APPEND MAKEASOUND_TEST_SOURCES HostedCLAPEditorTests.cpp)
                    list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundHostedEditor)
                    set(MAKEASOUND_TEST_CLAP_EDITORS ON)

                    if (APPLE)
                        list(APPEND MAKEASOUND_TEST_SOURCES
                                HostedCLAPEditorTests-macOS.mm)
                        set_source_files_properties(HostedCLAPEditorTests-macOS.mm
                                PROPERTIES COMPILE_OPTIONS -fobjc-arc)
                    elseif (WIN32)
                        list(APPEND MAKEASOUND_TEST_SOURCES
                                HostedCLAPEditorTests-Windows.cpp)
                        list(APPEND MAKEASOUND_TEST_TARGETS eacp-graphics)

                        # Out of unity: its windows.h defines near/far/min/max
                        # for every file after it in the batch.
                        set_source_files_properties(HostedCLAPEditorTests-Windows.cpp
                                PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
                    endif ()
                endif ()
            endif ()

            # Apps/PluginScanner, run as a program over the fixtures.
            if (TARGET PluginScanner)
                list(APPEND MAKEASOUND_TEST_SOURCES HostingScannerAppTests.cpp)
                set(MAKEASOUND_TEST_PLUGIN_SCANNER ON)
            endif ()

            # Apps/PluginHost: its Host headless, and the app as a scan worker.
            if (TARGET PluginHostCore)
                list(APPEND MAKEASOUND_TEST_SOURCES HostingPluginHostTests.cpp)
                list(APPEND MAKEASOUND_TEST_TARGETS PluginHostCore)
            endif ()

            if (TARGET PluginHost)
                list(APPEND MAKEASOUND_TEST_SOURCES HostingPluginHostAppTests.cpp)
                set(MAKEASOUND_TEST_PLUGIN_HOST ON)
            endif ()

            # The run loop a Linux host lends, and hosted editors in an X11
            # window, read back over the test's own xcb connection.
            if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
                list(APPEND MAKEASOUND_TEST_SOURCES HostedVST3RunLoopTests-Linux.cpp)

                if (TARGET MakeASoundHostedEditor)
                    find_package(PkgConfig REQUIRED)
                    pkg_check_modules(MAKEASOUND_TEST_XCB REQUIRED IMPORTED_TARGET xcb)

                    list(APPEND MAKEASOUND_TEST_SOURCES HostedEditorTests-Linux.cpp)
                    list(APPEND MAKEASOUND_TEST_TARGETS
                            MakeASoundHostedEditor eacp-graphics
                            PkgConfig::MAKEASOUND_TEST_XCB)

                    if (MAKEASOUND_TEST_CLAP_EDITORS)
                        list(APPEND MAKEASOUND_TEST_SOURCES
                                HostedCLAPEditorTests-Linux.cpp)
                    endif ()
                endif ()
            endif ()
        endif ()

        # Audio Units: Apple's own, found through the registry, and the test
        # module's own components, registered here and loaded directly.
        if (APPLE)
            list(APPEND MAKEASOUND_TEST_SOURCES HostingAUScanTests.cpp
                    HostedAURobustnessTests.cpp)

            if (TARGET MakeASoundAU)
                list(APPEND MAKEASOUND_TEST_SOURCES HostedAUTests.cpp)

                if (MAKEASOUND_TEST_HOST_FIXTURES)
                    list(APPEND MAKEASOUND_TEST_SOURCES HostedAUAutomationTests.cpp
                            HostedAUProgramsTests.cpp)
                endif ()
            endif ()

            # Hosted editors embedded in a plain NSView.
            if (TARGET MakeASoundHostedEditor AND TARGET MakeASoundAU
                    AND MAKEASOUND_TEST_HOST_FIXTURES)
                list(APPEND MAKEASOUND_TEST_SOURCES HostedEditorTests.mm)
                list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundHostedEditor)
                set_source_files_properties(HostedEditorTests.mm PROPERTIES
                        COMPILE_OPTIONS -fobjc-arc)
            endif ()
        endif ()
    endif ()

    # The validator library: its parts that need no plugin, and its core tests
    # over the fixtures (VST3, CLAP where built, and on macOS the Audio Units,
    # registered in process) and the fixtures broken on purpose.
    if (TARGET MakeASoundValidator)
        list(APPEND MAKEASOUND_TEST_SOURCES ValidatorReportTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundValidator)
        # Stressor's Scheduler driven directly, over a stand-in worker that
        # passes, fails, crashes, hangs or dies at exit as each job's name says:
        # no plugin, so no fixtures needed.
        if (TARGET StressorCore)
            list(APPEND MAKEASOUND_TEST_SOURCES SchedulerTests.cpp)
            list(APPEND MAKEASOUND_TEST_TARGETS StressorCore)

            # Its command line, parsed and written back, without a run; the
            # POSIX quoting read back by /bin/sh.
            list(APPEND MAKEASOUND_TEST_SOURCES StressorCommandLineTests.cpp)

            if (NOT WIN32)
                list(APPEND MAKEASOUND_TEST_SOURCES StressorQuotingTests-Default.cpp)
            endif ()

            add_executable(FakeValidateWorker FakeValidateWorker.cpp)
            target_link_libraries(FakeValidateWorker PRIVATE MakeASoundHosting eacp-core)

            # Its fault must end the process rather than open a dialog.
            if (WIN32)
                target_sources(FakeValidateWorker PRIVATE AssertReporting-Windows.cpp)
            endif ()
            set_makeasound_target_settings(FakeValidateWorker)
            _makeasound_test_unity(FakeValidateWorker)
            set(MAKEASOUND_TEST_SCHEDULER ON)

            # `Stressor gui`: its command line, and the window's progress
            # bar with no window (StressorUI, where eacp's UI is built).
            list(APPEND MAKEASOUND_TEST_SOURCES StressorGuiTests.cpp)

            if (TARGET StressorUI AND TARGET eacp-ui)
                list(APPEND MAKEASOUND_TEST_SOURCES StressorUITests.cpp)
                list(APPEND MAKEASOUND_TEST_TARGETS StressorUI)
            endif ()
        endif ()

        if (MAKEASOUND_TEST_HOST_FIXTURES)
            list(APPEND MAKEASOUND_TEST_SOURCES ValidatorTests.cpp)
            set(MAKEASOUND_TEST_VALIDATOR_FIXTURES ON)

            if (MAKEASOUND_TEST_HOST_FIXTURES_CLAP)
                list(APPEND MAKEASOUND_TEST_SOURCES ValidatorCLAPTests.cpp)
            endif ()

            if (APPLE AND TARGET HostFixtureEffect-AU)
                list(APPEND MAKEASOUND_TEST_SOURCES ValidatorAUTests.cpp)
            endif ()

            # The editor tests with real windows, through Stressor's own
            # editor support (StressorEditors); they skip where no window
            # can show.
            if (TARGET StressorEditors)
                list(APPEND MAKEASOUND_TEST_SOURCES ValidatorEditorTests.cpp)
                list(APPEND MAKEASOUND_TEST_TARGETS StressorEditors)

                if (MAKEASOUND_TEST_HOST_FIXTURES_CLAP)
                    list(APPEND MAKEASOUND_TEST_SOURCES ValidatorEditorCLAPTests.cpp)
                endif ()
            endif ()

            # Tools/Stressor run as a program over the fixtures: its run
            # modes, workers that crash and hang, reports and exit codes; on
            # macOS auval over Apple's own delay.
            if (TARGET Stressor)
                list(APPEND MAKEASOUND_TEST_SOURCES StressorToolTests.cpp)
                set(MAKEASOUND_TEST_STRESSOR ON)

                # Its Session and pollable scanner driven directly, with the
                # tool as their workers.
                list(APPEND MAKEASOUND_TEST_SOURCES StressorSessionTests.cpp)

                # The window's model (GuiModel) with no window, the tool as its
                # workers; over the two-plugin CLAP module where it is built.
                list(APPEND MAKEASOUND_TEST_SOURCES StressorGuiModelTests.cpp)

                if (MAKEASOUND_TEST_HOST_FIXTURES_CLAP)
                    list(APPEND MAKEASOUND_TEST_SOURCES
                            StressorGuiModelCLAPTests.cpp)
                endif ()

                if (APPLE)
                    list(APPEND MAKEASOUND_TEST_SOURCES StressorToolTests-macOS.cpp)
                endif ()
            endif ()
        endif ()
    endif ()

    # makeasound_add_plugin's bundle identifiers: CMake-level cases, and on macOS
    # two fixtures' built bundles.
    add_subdirectory(BundleIds)

    # makeasound_add_plugin's iOS orientation and device families.
    add_subdirectory(IOSShape)

    # makeasound_add_plugin's copy of each bundle into the user's plug-in folder.
    add_subdirectory(InstallBundles)
endif ()

# The suites that reach a MIDI backend directly, for whichever one the device
# library linked (Lib/Devices.cmake). With MAKEASOUND_MIDI_BACKEND=Null the façade
# itself is measured against the null backend instead.
get_property(makeasound_midi_backend GLOBAL PROPERTY MAKEASOUND_MIDI_BACKEND_IN_USE)

if (makeasound_midi_backend STREQUAL "CoreMIDI")
    list(APPEND MAKEASOUND_TEST_SOURCES CoreMIDIBackendTests.cpp)
elseif (makeasound_midi_backend STREQUAL "ALSA")
    # The ALSA backend's conversions are the one half of a platform backend that
    # can be measured without the platform: alsa-lib turns events into bytes and
    # back with no sequencer open, so these run on a container where the loopback
    # below has nothing to open.
    find_package(ALSA REQUIRED)

    list(APPEND MAKEASOUND_TEST_SOURCES ALSABackendTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS ALSA::ALSA)
elseif (makeasound_midi_backend STREQUAL "Null")
    list(APPEND MAKEASOUND_TEST_SOURCES NullMidiFacadeTests.cpp)
endif ()

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # miniaudio's PulseAudio device lookups, through its own context.
    list(APPEND MAKEASOUND_TEST_SOURCES PulseDeviceInfoTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS miniaudio)
endif ()

# The allocation suites interpose malloc/new through dlsym(RTLD_NEXT, ...), which
# only exists on Apple and Linux. Elsewhere the checker degrades to a stub, so the
# suites are left out of the build rather than compiled into something that reports
# zero allocations because nothing was watching.
#
# Test-only: linking AllocationsChecker compiles the interposers into this
# executable and nothing else. See CMake/FindScopedMemoryAllocations.cmake.
#
# No CI runner has MIDI hardware either, so the input path is measured through a
# virtual-port loopback: our own output sending into our own virtual input, which
# is a real platform round trip on macOS, iOS and Linux. Windows has no virtual
# ports, so there its input path is covered by the parser tests alone and every
# loopback case returns without asserting. A Linux box with no sequencer -
# a container with no /dev/snd/seq - is in the same position, and skips the same
# way rather than failing. Linux CI loads snd-seq-dummy and sets
# MAKEASOUND_REQUIRE_MIDI=1, which turns those skips into failures
# (MidiRequirement.h).
if (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(ScopedMemoryAllocations REQUIRED)

    list(APPEND MAKEASOUND_TEST_SOURCES
            AllocationTests.cpp
            RealtimeThreadAllocationTests.cpp)

    list(APPEND MAKEASOUND_TEST_TARGETS AllocationsChecker)

    if (MAKEASOUND_BUILD_PLUGIN)
        list(APPEND MAKEASOUND_TEST_SOURCES PluginAllocationTests.cpp)
    endif ()

    if (TARGET MakeASoundStandaloneCore)
        list(APPEND MAKEASOUND_TEST_SOURCES StandaloneAllocationTests.cpp)
    endif ()

    if (TARGET MakeASoundVST3)
        list(APPEND MAKEASOUND_TEST_SOURCES VST3AllocationTests.cpp)
    endif ()

    if (TARGET MakeASoundCLAP)
        list(APPEND MAKEASOUND_TEST_SOURCES CLAPAllocationTests.cpp)
    endif ()

    if (TARGET MakeASoundAU)
        list(APPEND MAKEASOUND_TEST_SOURCES AUAllocationTests.cpp)
    endif ()

    if (TARGET MakeASoundAUv3)
        list(APPEND MAKEASOUND_TEST_SOURCES AUv3AllocationTests.mm)
        list(APPEND MAKEASOUND_TEST_AUV3_SOURCES AUv3AllocationTests.mm)
    endif ()

    if (TARGET MakeASoundAAX)
        list(APPEND MAKEASOUND_TEST_SOURCES AAXAllocationTests.cpp)
    endif ()

    if (MAKEASOUND_TEST_HOST_FIXTURES)
        list(APPEND MAKEASOUND_TEST_SOURCES HostingAllocationTests.cpp)
    endif ()

    if (MAKEASOUND_TEST_HOST_FIXTURES_CLAP)
        list(APPEND MAKEASOUND_TEST_SOURCES HostingCLAPAllocationTests.cpp)
    endif ()

    if (TARGET MakeASoundHosting AND TARGET MakeASoundAU)
        list(APPEND MAKEASOUND_TEST_SOURCES HostingAUAllocationTests.cpp)
    endif ()

    # The validator's own allocation check, which this binary makes live.
    if (MAKEASOUND_TEST_VALIDATOR_FIXTURES)
        list(APPEND MAKEASOUND_TEST_SOURCES ValidatorAllocationTests.cpp)
    endif ()

    # The same drivers over the example plugins, one executable each, through
    # the function a consumer calls (CMake/MakeASoundAllocationTests.cmake).
    if (MAKEASOUND_BUILD_PLUGIN)
        add_subdirectory(PluginAllocations)
    endif ()
endif ()

# NanoTest registers one ctest case per nano::test() and re-runs the binary with
# --test <name>, so `ctest` lists each case individually. Link MakeASound so the
# suite can grow to cover the whole public surface, not just the header-only
# pieces.
nano_add_executable(MakeASoundTests
        SOURCES ${MAKEASOUND_TEST_SOURCES}
        TARGETS ${MAKEASOUND_TEST_TARGETS})

# The cases that open a named virtual MIDI port take one lock, so `ctest -j` runs
# them one at a time (see the file). Appended after NanoTest's own include, which
# defines the cases it reads.
set_property(DIRECTORY APPEND PROPERTY
        TEST_INCLUDE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/VirtualMidiPortLock.cmake")

# Likewise the hosted editor cases, which share an X server whose DPI one of them
# changes (see the file).
set_property(DIRECTORY APPEND PROPERTY
        TEST_INCLUDE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/HostedEditorLock.cmake")

# And the case that opens a voice-processing unit, which disturbs every other
# stream on its devices (see the file).
set_property(DIRECTORY APPEND PROPERTY
        TEST_INCLUDE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/VoiceProcessingSerial.cmake")

# Release LTO as every target of ours has: eacp's Release archives are LTO bitcode
# under Clang, which a link without -flto cannot read.
set_target_properties(MakeASoundTests PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
_makeasound_test_unity(MakeASoundTests)

# VST3Common.h renames IEditController's setState/getState while it includes the
# SDK, and has to come before any other SDK header: a unity batch is one TU, so
# it opens each batch rather than relying on which suite comes first.
if (MAKEASOUND_UNITY_BUILD_TESTS AND TARGET vst3sdk)
    set_target_properties(MakeASoundTests PROPERTIES UNITY_BUILD_CODE_BEFORE_INCLUDE
            "#include <MakeASound/Plugin/VST3/VST3Common.h>")
endif ()

if (MAKEASOUND_TEST_AUV3_SOURCES)
    set_source_files_properties(${MAKEASOUND_TEST_AUV3_SOURCES} PROPERTIES
            COMPILE_OPTIONS -fobjc-arc
            COMPILE_DEFINITIONS MAKEASOUND_AUV3_CLASS_SUFFIX=MakeASoundTests)
endif ()

if (MAKEASOUND_TEST_FAKE_SCAN_WORKER)
    add_dependencies(MakeASoundTests FakeScanWorker)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_FAKE_SCAN_WORKER="$<TARGET_FILE:FakeScanWorker>")
endif ()

if (MAKEASOUND_TEST_HOST_FIXTURES)
    add_dependencies(MakeASoundTests
            HostFixtureEffect-VST3 HostFixtureInstrument-VST3
            HostFixtureScanCrash-VST3 HostFixtureScanHang-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_VST3_DIR="${MAKEASOUND_HOST_FIXTURE_VST3_DIR}")

    # The automation fixture, in every format it builds as.
    add_dependencies(MakeASoundTests HostFixtureAutomation-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR="${MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR}")

    # The programs fixture, likewise.
    add_dependencies(MakeASoundTests HostFixturePrograms-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR="${MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR}")

    if (TARGET HostFixtureEffect-AU)
        add_dependencies(MakeASoundTests
                HostFixtureEffect-AU HostFixtureInstrument-AU
                HostFixtureAutomation-AU HostFixturePrograms-AU)
        target_compile_definitions(MakeASoundTests PRIVATE
                MAKEASOUND_HOST_FIXTURE_AU_DIR="${MAKEASOUND_HOST_FIXTURE_AU_DIR}")
    endif ()
endif ()

if (MAKEASOUND_TEST_HOST_FIXTURES_CLAP)
    add_dependencies(MakeASoundTests
            HostFixtureEffect-CLAP HostFixtureInstrument-CLAP
            HostFixtureScanCrash-CLAP HostFixtureScanHang-CLAP HostFixturePair-CLAP
            HostFixtureAutomation-CLAP HostFixturePrograms-CLAP)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_CLAP_DIR="${MAKEASOUND_HOST_FIXTURE_CLAP_DIR}")

    # The instrument's editor, and the gui extension offering it, exist only
    # with eacp graphics and the plugin UI.
    if (TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
        target_compile_definitions(MakeASoundTests PRIVATE
                MAKEASOUND_HOST_FIXTURE_CLAP_HAS_EDITOR=1)
    else ()
        target_compile_definitions(MakeASoundTests PRIVATE
                MAKEASOUND_HOST_FIXTURE_CLAP_HAS_EDITOR=0)
    endif ()
endif ()

if (MAKEASOUND_TEST_VALIDATOR_FIXTURES)
    add_dependencies(MakeASoundTests
            HostFixtureBrokenNaN-VST3 HostFixtureBrokenAllocates-VST3
            HostFixtureBrokenState-VST3 HostFixtureBrokenDiscrete-VST3
            HostFixtureBrokenLocale-VST3 HostFixtureDependentState-VST3
            HostFixtureBrokenAutomation-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_BROKEN_DIR="${MAKEASOUND_HOST_FIXTURE_BROKEN_DIR}")
endif ()

if (MAKEASOUND_TEST_SCHEDULER)
    add_dependencies(MakeASoundTests FakeValidateWorker)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_FAKE_VALIDATE_WORKER="$<TARGET_FILE:FakeValidateWorker>")
endif ()

if (MAKEASOUND_TEST_STRESSOR)
    add_dependencies(MakeASoundTests Stressor
            HostFixtureBrokenCrash-VST3 HostFixtureBrokenHang-VST3
            HostFixtureBrokenExitCrash-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_STRESSOR="$<TARGET_FILE:Stressor>")
endif ()

if (MAKEASOUND_BUNDLE_ID_FIXTURES)
    add_dependencies(MakeASoundTests ${MAKEASOUND_BUNDLE_ID_FIXTURES})
endif ()

if (MAKEASOUND_TEST_PLUGIN_SCANNER)
    add_dependencies(MakeASoundTests PluginScanner)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_PLUGIN_SCANNER="$<TARGET_FILE:PluginScanner>")
endif ()

if (MAKEASOUND_TEST_PLUGIN_HOST)
    add_dependencies(MakeASoundTests PluginHost)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_PLUGIN_HOST="$<TARGET_FILE:PluginHost>")
endif ()

if (MAKEASOUND_TEST_AU_VIEW)
    target_compile_definitions(MakeASoundTests PRIVATE MAKEASOUND_AU_HAS_VIEW=1)
endif ()

if (MAKEASOUND_TEST_IDENTITY)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_TEST_IDENTITY_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Identity")
endif ()
