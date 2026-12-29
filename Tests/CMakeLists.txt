set(CMAKE_FOLDER Tests)

find_package(NanoTest REQUIRED)

# The slow cases, labelled `nightly`: CI's regular runs skip them (`ctest -LE
# nightly`), the scheduled nightly run runs them.
set(makeasound_nightly_tests
        "^StressorTool/"
        "^StressorGuiModel/"
        "^Validator/"
        "^ValidatorEditor/"
        "^Files/Hardening/fileOffsetsPastTwoGigabytes$"
        "^Files/WavWriter/switchesToRF64PastTheRiffLimit$"
        "^Visualizer/drawsEverySceneAtTwoSizes$"
        "^Visualizer/drawsTheSameImageWhenNoTimePasses$")
list(JOIN makeasound_nightly_tests "|" makeasound_nightly_matching)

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

# A test-side target: Release LTO, as every target of ours (eacp's Release
# archives are LTO bitcode under Clang), and a unity build under
# MAKEASOUND_UNITY_BUILD_TESTS. Per target rather than CMAKE_UNITY_BUILD, since
# the fixture plugins follow MAKEASOUND_UNITY_BUILD as every plugin does.
function(_makeasound_test_target target)
    set_target_properties(${target} PROPERTIES
            INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE
            UNITY_BUILD ${MAKEASOUND_UNITY_BUILD_TESTS})
endfunction()

# On the web a suite runs under node (NanoTest registers it as one entry, run
# through CMAKE_CROSSCOMPILING_EMULATOR) on node's own file system. NESTED_PUMP,
# for a suite that waits in eacp's loop, links JSPI, so its node is eacp's test
# node, the one that has it. THREADS makes it an eacp THREADS executable.
function(_makeasound_web_suite target)
    cmake_parse_arguments(PARSE_ARGV 1 WEB "NESTED_PUMP;THREADS" "" "")

    if (NOT EMSCRIPTEN)
        return()
    endif ()

    set(threads "")

    if (WEB_THREADS)
        set(threads THREADS)
    endif ()

    if (WEB_NESTED_PUMP)
        eacp_web_executable(${target} NODE_FILESYSTEM NESTED_PUMP NO_GALLERY ${threads})
        set_target_properties(${target} PROPERTIES
                CROSSCOMPILING_EMULATOR "${EACP_WEB_TEST_NODE}")
    else ()
        eacp_web_executable(${target} NODE_FILESYSTEM NO_GALLERY ${threads})
    endif ()
endfunction()

nano_add_executable(MakeASoundCoreTests
        SOURCES CoreTests.cpp CoreHashTests.cpp
        CoreMathTests.cpp
        TARGETS MakeASoundCore)
_makeasound_test_target(MakeASoundCoreTests)
_makeasound_web_suite(MakeASoundCoreTests)
target_sources(MakeASoundCoreTests PRIVATE TextTests.cpp SampleFifoTests.cpp)

# The audio-file library over the core alone, so it runs in a core-only build too.
# The core's byte-order helpers are tested here, beside the readers built on them.
nano_add_executable(MakeASoundFilesTests
        SOURCES FilesWavReaderTests.cpp FilesWavWriterTests.cpp
        FilesAiffReaderTests.cpp FilesAiffWriterTests.cpp FilesStreamTests.cpp
        FilesHardeningTests.cpp FilesAudioFileLoadingTests.cpp
        FilesFrameConversionTests.cpp CoreByteOrderTests.cpp
        FilesAllocationHook.cpp
        TARGETS MakeASoundFiles
        NIGHTLY_MATCHING "${makeasound_nightly_matching}")
_makeasound_test_target(MakeASoundFilesTests)
_makeasound_web_suite(MakeASoundFilesTests)

# The impulse response player, on no device or plugin library. Its cases need
# threads, which node's suites do not have.
if (NOT EMSCRIPTEN)
    nano_add_executable(MakeASoundConvolutionTests
            SOURCES IRPlayerTests.cpp FilesAllocationHook.cpp
            TARGETS MakeASoundConvolution)
    _makeasound_test_target(MakeASoundConvolutionTests)
endif ()

# Ogg Vorbis, only with MAKEASOUND_BUILD_OGG_VORBIS. Its fixture, Fixtures/Tone.ogg,
# reaches the cases as ToneOgg.inc, its bytes written out at configure time (see
# OggVorbisFixture.h); file(CONFIGURE) rewrites it only when they change.
if (MAKEASOUND_BUILD_OGG_VORBIS)
    set(ogg_fixture "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/Tone.ogg")
    set(ogg_generated "${CMAKE_CURRENT_BINARY_DIR}/OggVorbisFixture")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ogg_fixture}")

    file(READ "${ogg_fixture}" ogg_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ogg_bytes "${ogg_hex}")
    file(CONFIGURE OUTPUT "${ogg_generated}/ToneOgg.inc" CONTENT "${ogg_bytes}\n")

    target_sources(MakeASoundFilesTests PRIVATE FilesOggVorbisReaderTests.cpp)
    target_include_directories(MakeASoundFilesTests PRIVATE "${ogg_generated}")
endif ()

# FLAC, only with MAKEASOUND_BUILD_FLAC. Its fixtures reach the cases the same way,
# as <name>Flac.inc (see FlacFixture.h).
if (MAKEASOUND_BUILD_FLAC)
    set(flac_generated "${CMAKE_CURRENT_BINARY_DIR}/FlacFixture")

    foreach (name IN ITEMS Stereo16 Mono24 Mono8 Stereo32)
        set(flac_fixture "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/${name}.flac")
        set_property(DIRECTORY APPEND PROPERTY
                CMAKE_CONFIGURE_DEPENDS "${flac_fixture}")

        file(READ "${flac_fixture}" flac_hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," flac_bytes "${flac_hex}")
        file(CONFIGURE OUTPUT "${flac_generated}/${name}Flac.inc"
                CONTENT "${flac_bytes}\n")
    endforeach ()

    target_sources(MakeASoundFilesTests PRIVATE
            FilesFlacReaderTests.cpp
            FilesFlacWriterTests.cpp
            FilesAudioFileLoadingFlacTests.cpp)
    target_include_directories(MakeASoundFilesTests PRIVATE "${flac_generated}")
else ()
    target_sources(MakeASoundFilesTests PRIVATE FilesAudioFileLoadingFlacOffTests.cpp)
endif ()

# MSampler rendered offline, pumping eacp's message loop to see samples freed on
# the message thread; MSamplerPlayer too where the device library is built.
if (TARGET MSampler)
    set(MSAMPLER_TEST_SOURCES
            MSamplerTests.cpp MSamplerVoiceTests.cpp FilesAllocationHook.cpp)
    set(MSAMPLER_TEST_TARGETS MSampler)

    # The Ogg Vorbis loader's cases, or without it the one that it loads nothing.
    if (MAKEASOUND_BUILD_OGG_VORBIS)
        list(APPEND MSAMPLER_TEST_SOURCES MSamplerOggVorbisTests.cpp)
    else ()
        list(APPEND MSAMPLER_TEST_SOURCES MSamplerOggVorbisOffTests.cpp)
    endif ()

    # The FLAC loader's, the same way.
    if (MAKEASOUND_BUILD_FLAC)
        list(APPEND MSAMPLER_TEST_SOURCES MSamplerFlacTests.cpp)
    else ()
        list(APPEND MSAMPLER_TEST_SOURCES MSamplerFlacOffTests.cpp)
    endif ()

    # Not on the web, whose suites run under node, which has no audio device.
    if (TARGET MSamplerPlayer AND NOT EMSCRIPTEN)
        list(APPEND MSAMPLER_TEST_SOURCES MSamplerPlayerTests.cpp)
        list(APPEND MSAMPLER_TEST_TARGETS MSamplerPlayer)
    endif ()

    nano_add_executable(MSamplerTests
            SOURCES ${MSAMPLER_TEST_SOURCES}
            TARGETS ${MSAMPLER_TEST_TARGETS})
    _makeasound_test_target(MSamplerTests)
    _makeasound_web_suite(MSamplerTests NESTED_PUMP)

    if (MAKEASOUND_BUILD_OGG_VORBIS)
        target_include_directories(MSamplerTests PRIVATE "${ogg_generated}")
    endif ()

    if (MAKEASOUND_BUILD_FLAC)
        target_include_directories(MSamplerTests PRIVATE "${flac_generated}")
    endif ()
endif ()

# The main suite covers the device library, so a core-only build stops here.
if (NOT TARGET MakeASound)
    message(STATUS "MakeASoundTests skipped (needs MAKEASOUND_BUILD_DEVICES)")
    return()
endif ()

set(MAKEASOUND_TEST_SOURCES
        SPSCQueueTests.cpp
        SampleFifoTests.cpp
        BufferTests.cpp
        ProcessContextTests.cpp
        EngineTests.cpp
        DeviceInfoTests.cpp
        DeviceBackendTests.cpp
        DeviceManagerTests.cpp
        AudioSessionTests.cpp
        VoiceProcessingTests.cpp
        MiniAudioNotificationTests.cpp
        MiniAudioDeviceInfoTests.cpp
        MidiParserTests.cpp
        MidiFileTests.cpp
        MidiManagerTests.cpp
        NullMidiBackendTests.cpp
        RealtimeTests.cpp
        ConvolverTests.cpp
        FFTTests.cpp
        MultiChannelConvolverTests.cpp
        SincResamplerTests.cpp
        TestSynthTests.cpp)

# miniaudio for the suites that drive the backend behind DeviceManager's pimpl
# directly. eacp-core, for threads, locks, sleeps and the message loop, comes
# through the core.
set(MAKEASOUND_TEST_TARGETS MakeASound MakeASoundDSP ESIMD miniaudio)

if (TARGET MakeASoundGPU)
    list(APPEND MAKEASOUND_TEST_SOURCES
            GPUFFTTests.cpp
            GPUSpectrumAnalyzerTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundGPU)
endif ()

if (TARGET VisualizerHeadless)
    list(APPEND MAKEASOUND_TEST_SOURCES VisualizerTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS VisualizerHeadless VisualizerCore)
endif ()

if (TARGET ConvolutionReverbCore)
    list(APPEND MAKEASOUND_TEST_SOURCES ConvolutionReverbTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS ConvolutionReverbCore)
endif ()

# The voice-processing backend, Apple's only, driven through its event entry point.
if (APPLE)
    list(APPEND MAKEASOUND_TEST_SOURCES VoiceIONotificationTests.cpp)
endif ()

# Speech's helpers, the Recognizer's callback rules over a scripted session, the
# AudioFeed, and the platform's answers without usage descriptions: nothing asks
# the user and no microphone opens.
if (TARGET MakeASoundSpeech)
    list(APPEND MAKEASOUND_TEST_SOURCES SpeechTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundSpeech)
endif ()

# The ASIO driver layer over a scripted IASIO: no installed driver is loaded.
if (TARGET asiosdk)
    list(APPEND MAKEASOUND_TEST_SOURCES ASIOTests-Windows.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS asiosdk)
    makeasound_isolate_windows_sources(NO_DEFINES ASIOTests-Windows.cpp)
    list(APPEND MAKEASOUND_TEST_SOURCES ASIOSampleConversionTests-Windows.cpp)
    makeasound_isolate_windows_sources(NO_DEFINES ASIOSampleConversionTests-Windows.cpp)

    # The backend's own executable, for FilesAllocationHook.cpp: the allocation
    # suites below do not run on Windows.
    nano_add_executable(MakeASoundASIOTests
            SOURCES ASIODeviceManagerTests-Windows.cpp ASIOControlPanelTests-Windows.cpp
                    FilesAllocationHook.cpp
            TARGETS MakeASound MakeASoundFiles miniaudio asiosdk)
    makeasound_isolate_windows_sources(NO_DEFINES ASIODeviceManagerTests-Windows.cpp
            ASIOControlPanelTests-Windows.cpp)
    _makeasound_test_target(MakeASoundASIOTests)
endif ()

# A Debug assertion on Windows otherwise opens a dialog no CI runner dismisses;
# this TU routes it to stderr and aborts, so a case fails instead.
if (WIN32)
    list(APPEND MAKEASOUND_TEST_SOURCES AssertReporting-Windows.cpp)
    makeasound_isolate_windows_sources(NO_DEFINES AssertReporting-Windows.cpp)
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
            TamberPlugStateTests.cpp
            VersionTests.cpp)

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
        if (LINUX)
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
            makeasound_isolate_windows_sources(NO_DEFINES VST3ViewTests-Windows.cpp)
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
            elseif (WIN32)
                set(clap_gui_platform CLAPGuiTests-Windows.cpp)
                makeasound_isolate_windows_sources(NO_DEFINES CLAPGuiTests-Windows.cpp)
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
    # stay C++20 and include no adapter header. AUTestPortFactory.cpp: the factory
    # over JucePort.h's JUCE-scheme descriptions. AUTestPluginAccess.cpp: the
    # plugin behind a unit, asked of its adapter.
    if (TARGET MakeASoundAU)
        get_target_property(au_view_source MakeASoundAU MAKEASOUND_AU_VIEW_SOURCE)
        _makeasound_add_au_test_module(MakeASoundAUTestModule
                MakeASoundAUView_MakeASoundTests
                UNITY ${MAKEASOUND_UNITY_BUILD_TESTS}
                SOURCES AUTestPortFactory.cpp AUTestPluginAccess.cpp)

        list(APPEND MAKEASOUND_TEST_SOURCES AUTests.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAUTestModule MakeASoundAUDescribe)

        # The view's size policy and placement, opened through its factory class.
        if (au_view_source MATCHES "CocoaUI\\.mm$")
            set(MAKEASOUND_TEST_AU_VIEW ON)
            list(APPEND MAKEASOUND_TEST_SOURCES AUViewTests.mm)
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

    # The AAX adapter hosted in-process over fakes of the SDK's host interfaces,
    # and its view over a fake view container where the view is built.
    if (TARGET MakeASoundAAX)
        list(APPEND MAKEASOUND_TEST_SOURCES AAXTests.cpp IdentityManifestAAX.cpp)
        list(APPEND MAKEASOUND_TEST_TARGETS MakeASoundAAX)

        if (TARGET MakeASoundPluginUI AND TARGET eacp-graphics)
            list(APPEND MAKEASOUND_TEST_SOURCES AAXViewTests.cpp)
        endif ()
    endif ()

    # Hosting third-party plugins: the scan pipeline and the cache. The test binary
    # links the library directly rather than through makeasound_enable_hosting,
    # whose sealed exports would hide the allocation suites' operator new from the
    # system libraries.
    if (TARGET MakeASoundHosting)
        # Apps/ is not always configured.
        if (NOT TARGET MakeASoundScanProtocol)
            add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../Apps/ScanProtocol
                    ${CMAKE_CURRENT_BINARY_DIR}/ScanProtocol)
        endif ()

        list(APPEND MAKEASOUND_TEST_SOURCES
                HostingAudioUnitTripleTests.cpp HostingCacheTests.cpp
                HostingJuceCompatTests.cpp HostingScanTests.cpp
                HostingScopedFlagTests.cpp HostingSearchFoldersTests.cpp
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
        if (LINUX)
            list(APPEND MAKEASOUND_TEST_SOURCES
                    HostingVST3FoldersTests-Linux.cpp HostingStampTests-Linux.cpp)
        endif ()

        # A stand-in scan worker whose misbehaviour the command line picks
        # (crash, abort, hang, garbage, the old marker), for the scan suites, and
        # the streaming, faulting and spawning modes the worker pool's suite uses.
        add_executable(FakeScanWorker FakeScanWorker.cpp)
        makeasound_enable_hosting(FakeScanWorker)
        target_link_libraries(FakeScanWorker PRIVATE MakeASoundScanProtocol)

        # Its abort, and the crash fixture's, must end the process rather than
        # open a dialog no CI runner dismisses; and its stdout is binary, so the
        # pool suite sees the bytes it prints.
        if (WIN32)
            target_sources(FakeScanWorker PRIVATE AssertReporting-Windows.cpp
                    BinaryStdout-Windows.cpp)
        endif ()
        set_makeasound_target_settings(FakeScanWorker)
        _makeasound_test_target(FakeScanWorker)
        set(MAKEASOUND_TEST_FAKE_SCAN_WORKER ON)

        # Real VST3 modules to scan: the fixtures, built beside the suite.
        if (TARGET MakeASoundVST3)
            add_subdirectory(HostFixtures)
            list(APPEND MAKEASOUND_TEST_SOURCES HostingVST3ScanTests.cpp HostedVST3Tests.cpp
                    HostedAutomationTests.cpp HostedProgramsTests.cpp)
            set(MAKEASOUND_TEST_HOST_FIXTURES ON)

            # The same fixtures as CLAP modules, where the adapter builds them
            # (and so the hosting library scans CLAP).
            if (TARGET MakeASoundCLAP)
                list(APPEND MAKEASOUND_TEST_SOURCES HostingCLAPScanTests.cpp
                        HostedCLAPTests.cpp HostedCLAPAutomationTests.cpp
                        HostedCLAPProgramsTests.cpp)
                set(MAKEASOUND_TEST_HOST_FIXTURES_CLAP ON)

                # clap.posix-fd-support, which the host offers on Linux only.
                if (LINUX)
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
                    elseif (WIN32)
                        list(APPEND MAKEASOUND_TEST_SOURCES
                                HostedCLAPEditorTests-Windows.cpp)
                        list(APPEND MAKEASOUND_TEST_TARGETS eacp-graphics)
                        makeasound_isolate_windows_sources(NO_DEFINES
                                HostedCLAPEditorTests-Windows.cpp)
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
            if (LINUX)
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

            # The command line's live status line, without a terminal.
            list(APPEND MAKEASOUND_TEST_SOURCES StressorLiveStatusTests.cpp)

            if (NOT WIN32)
                list(APPEND MAKEASOUND_TEST_SOURCES StressorQuotingTests-Default.cpp)
            endif ()

            add_executable(FakeValidateWorker FakeValidateWorker.cpp)
            target_link_libraries(FakeValidateWorker PRIVATE MakeASoundHosting)

            # Its fault must end the process rather than open a dialog.
            if (WIN32)
                target_sources(FakeValidateWorker PRIVATE AssertReporting-Windows.cpp)
            endif ()
            set_makeasound_target_settings(FakeValidateWorker)
            _makeasound_test_target(FakeValidateWorker)
            set(MAKEASOUND_TEST_SCHEDULER ON)

            # `Stressor gui`: its command line, and the window's progress
            # bar with no window (StressorUI, where eacp's UI is built).
            list(APPEND MAKEASOUND_TEST_SOURCES StressorGuiTests.cpp)

            if (TARGET eacp-ui)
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

    # makeasound_add_plugin, checked at the CMake level: CMake/<NAME> runs SCRIPT
    # in script mode over MakeASoundPlugin.cmake with CASE; with EXPECT_ERROR it
    # passes only on output matching it (CMake wraps a long message, so any space
    # in the regex may have become a newline).
    function(_makeasound_cmake_script_test name case script)
        cmake_parse_arguments(PARSE_ARGV 3 SCRIPT_TEST "" "EXPECT_ERROR" "")
        add_test(NAME CMake/${name}
                COMMAND ${CMAKE_COMMAND}
                        -D "PLUGIN_CMAKE=${PROJECT_SOURCE_DIR}/CMake/MakeASoundPlugin.cmake"
                        -D CASE=${case} -P "${CMAKE_CURRENT_SOURCE_DIR}/${script}")

        if (DEFINED SCRIPT_TEST_EXPECT_ERROR)
            set_tests_properties(CMake/${name} PROPERTIES
                    PASS_REGULAR_EXPRESSION "${SCRIPT_TEST_EXPECT_ERROR}")
        endif ()
    endfunction()

    add_subdirectory(BundleIds)
    add_subdirectory(IOSShape)
    add_subdirectory(InstallBundles)
    add_subdirectory(VersionInfo)

    # The VERSIONINFO the Windows fixtures were given, read back through the
    # Win32 version API, as an installer reads it; each binary's path a
    # definition on this source alone, the identities it expects from the
    # header VersionInfo generates.
    if (MAKEASOUND_VERSION_INFO_FIXTURES)
        list(APPEND MAKEASOUND_TEST_SOURCES VersionInfoTests-Windows.cpp)
        makeasound_isolate_windows_sources(VersionInfoTests-Windows.cpp)
        set_property(SOURCE VersionInfoTests-Windows.cpp APPEND PROPERTY
                COMPILE_DEFINITIONS ${MAKEASOUND_VERSION_INFO_DEFINITIONS})
        set_property(SOURCE VersionInfoTests-Windows.cpp APPEND PROPERTY
                INCLUDE_DIRECTORIES "${MAKEASOUND_VERSION_INFO_INCLUDE_DIR}")
    endif ()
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

if (LINUX)
    # miniaudio's PulseAudio device lookups, through its own context.
    list(APPEND MAKEASOUND_TEST_SOURCES PulseDeviceInfoTests.cpp)
    list(APPEND MAKEASOUND_TEST_TARGETS miniaudio)
endif ()

# The allocation suites interpose malloc/new through dlsym(RTLD_NEXT, ...), which
# only Apple and Linux have; elsewhere the checker is a stub that would report
# zero allocations, so the suites are left out. See
# CMake/FindScopedMemoryAllocations.cmake.
if (APPLE OR LINUX)
    find_package(ScopedMemoryAllocations REQUIRED)

    list(APPEND MAKEASOUND_TEST_SOURCES
            AllocationTests.cpp
            RealtimeThreadAllocationTests.cpp)

    list(APPEND MAKEASOUND_TEST_TARGETS AllocationsChecker MakeASoundConvolution)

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

nano_add_executable(MakeASoundTests
        SOURCES ${MAKEASOUND_TEST_SOURCES}
        TARGETS ${MAKEASOUND_TEST_TARGETS}
        NIGHTLY_MATCHING "${makeasound_nightly_matching}")
_makeasound_test_target(MakeASoundTests)
_makeasound_web_suite(MakeASoundTests NESTED_PUMP)

# On the web it is built but not run as a whole: its device cases need an audio
# device, which node has none of. Run its other groups with --test-group.
if (EMSCRIPTEN)
    set_tests_properties(MakeASoundTests PROPERTIES DISABLED TRUE)

    # A group that needs no device, run so that the device library's web link
    # loads and runs.
    add_test(NAME MakeASoundTests.MiniAudioDeviceInfo
            COMMAND MakeASoundTests --test-group MiniAudioDeviceInfo)

    # Which backends a web executable has, under node, built without threads
    # and as THREADS, which also links the AudioWorklet one.
    foreach (suite IN ITEMS WebAudioBackendTests WebAudioBackendThreadsTests)
        nano_add_executable(${suite}
                SOURCES WebAudioBackendTests.cpp
                TARGETS MakeASound miniaudio)
        _makeasound_test_target(${suite})
    endforeach ()

    _makeasound_web_suite(WebAudioBackendTests)
    _makeasound_web_suite(WebAudioBackendThreadsTests THREADS)

    if (EACP_WEB_ATOMICS)
        add_subdirectory(WebAudioWorklet)
    endif ()
endif ()

# Cases that must not run beside each other under `ctest -j`: those opening a
# named virtual MIDI port, the hosted editor cases sharing an X server whose DPI
# one changes, and the voice-processing case (see each file). Appended after
# NanoTest's own include, which defines the cases they read.
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/VirtualMidiPortLock.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/HostedEditorLock.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/VoiceProcessingSerial.cmake")

# A program the suite runs: built before it, its path compiled in as <define>.
function(_makeasound_test_tool target define)
    add_dependencies(MakeASoundTests ${target})
    target_compile_definitions(MakeASoundTests PRIVATE
            ${define}="$<TARGET_FILE:${target}>")
endfunction()

esimd_target_supports_avx2(MakeASoundFFTKernel has_avx2_fft_kernel)
target_compile_definitions(MakeASoundTests PRIVATE
        MAKEASOUND_HAS_AVX2_FFT_KERNEL=$<BOOL:${has_avx2_fft_kernel}>)

esimd_target_supports_avx2(MakeASoundSincKernel has_avx2_sinc_kernel)
target_compile_definitions(MakeASoundTests PRIVATE
        MAKEASOUND_HAS_AVX2_SINC_KERNEL=$<BOOL:${has_avx2_sinc_kernel}>)

# VST3Common.h opens each unity batch (CMake/MakeASoundAllocationTests.cmake).
if (TARGET vst3sdk)
    _makeasound_vst3_unity_prelude(MakeASoundTests)
endif ()

# Every Objective-C++ source is ARC, and the AUv3 sources' class suffix is the
# tests' own (only ClassNames.h reads it). Both are target-wide rather than per
# source: a source with its own options or definitions falls out of its unity
# batch.
if (APPLE)
    target_compile_options(MakeASoundTests PRIVATE
            $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    set_target_properties(MakeASoundTests PROPERTIES
            XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES)
endif ()

if (MAKEASOUND_TEST_AUV3_SOURCES)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_AUV3_CLASS_SUFFIX=MakeASoundTests)
endif ()

if (MAKEASOUND_TEST_FAKE_SCAN_WORKER)
    _makeasound_test_tool(FakeScanWorker MAKEASOUND_FAKE_SCAN_WORKER)
endif ()

if (MAKEASOUND_TEST_HOST_FIXTURES)
    add_dependencies(MakeASoundTests
            HostFixtureEffect-VST3 HostFixtureInstrument-VST3
            HostFixtureScanCrash-VST3 HostFixtureScanHang-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_VST3_DIR="${MAKEASOUND_HOST_FIXTURE_VST3_DIR}")

    add_dependencies(MakeASoundTests HostFixtureAutomation-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR="${MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR}")

    add_dependencies(MakeASoundTests HostFixturePrograms-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR="${MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR}")

    add_dependencies(MakeASoundTests HostFixtureSingleObject-VST3)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_HOST_FIXTURE_SINGLE_OBJECT_DIR="${MAKEASOUND_HOST_FIXTURE_SINGLE_OBJECT_DIR}")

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
    _makeasound_test_tool(FakeValidateWorker MAKEASOUND_FAKE_VALIDATE_WORKER)
endif ()

if (MAKEASOUND_TEST_STRESSOR)
    add_dependencies(MakeASoundTests
            HostFixtureBrokenCrash-VST3 HostFixtureBrokenHang-VST3
            HostFixtureBrokenExitCrash-VST3)
    _makeasound_test_tool(Stressor MAKEASOUND_STRESSOR)

    get_target_property(stressor_binary_dir Stressor BINARY_DIR)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_STRESSOR_RELEASE_MANIFEST="${stressor_binary_dir}/StressorRelease.json"
            MAKEASOUND_PROJECT_VERSION="${MakeASound_VERSION}")
endif ()

if (MAKEASOUND_BUNDLE_ID_FIXTURES)
    add_dependencies(MakeASoundTests ${MAKEASOUND_BUNDLE_ID_FIXTURES})
endif ()

if (MAKEASOUND_VERSION_INFO_FIXTURES)
    add_dependencies(MakeASoundTests ${MAKEASOUND_VERSION_INFO_FIXTURES})
    target_link_libraries(MakeASoundTests PRIVATE version)
endif ()

if (MAKEASOUND_TEST_PLUGIN_SCANNER)
    _makeasound_test_tool(PluginScanner MAKEASOUND_PLUGIN_SCANNER)
endif ()

if (MAKEASOUND_TEST_PLUGIN_HOST)
    _makeasound_test_tool(PluginHost MAKEASOUND_PLUGIN_HOST)
endif ()

if (MAKEASOUND_TEST_AU_VIEW)
    target_compile_definitions(MakeASoundTests PRIVATE MAKEASOUND_AU_HAS_VIEW=1)
endif ()

if (MAKEASOUND_TEST_IDENTITY)
    target_compile_definitions(MakeASoundTests PRIVATE
            MAKEASOUND_TEST_IDENTITY_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Identity")
endif ()
