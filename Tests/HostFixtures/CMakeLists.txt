# Fixture plugins for the hosting suites: real VST3 modules built by this tree,
# so no test needs a third-party plugin. Never installed, and built into
# <build>/HostFixtures rather than <build>/VST3, where a validator sweep of the
# examples would find them (and the crash fixture would end it).
#
#   HostFixtureEffect      stereo in and out plus a mono sidechain, a skewed
#                          parameter; also takes mono main buses and a stereo
#                          or no sidechain, for the layout queries
#   HostFixtureInstrument  MIDI in and out, stereo out, a fixed-size editor that
#                          resizes itself (none without eacp graphics)
#   HostFixtureScanCrash   abort()s when the factory creates it
#   HostFixtureScanHang    sleeps past any scan timeout when created
#
# The crash and hang fixtures are scanned only out of process, through a worker:
# in the test process they would take the suite down with them.
#
# On macOS the effect and the instrument are Audio Units too, in
# <build>/HostFixtures/AU, which no AU registry looks in. A test loads the
# component's own factory out of the bundle and registers it in its process
# (AudioComponentRegister), so nothing is ever found through the registry.
#
# With MAKEASOUND_BUILD_CLAP all four are CLAP modules as well, in
# <build>/HostFixtures/CLAP, with HostFixturePair (two plugins in one module).
set(host_fixture_dir "${CMAKE_BINARY_DIR}/HostFixtures")

foreach (fixture Effect Instrument ScanCrash ScanHang)
    set(fixture_formats VST3)

    if (fixture MATCHES "^(Effect|Instrument)$" AND TARGET MakeASoundAU)
        list(APPEND fixture_formats AU)
    endif ()

    if (TARGET MakeASoundCLAP)
        list(APPEND fixture_formats CLAP)
    endif ()

    makeasound_add_plugin(HostFixture${fixture}
            FORMATS ${fixture_formats}
            OUTPUT_NAME "HostFixture${fixture}"
            BUNDLE_DIRECTORY "${host_fixture_dir}"
            NO_INSTALL
            FOLDER Tests/HostFixtures
            SOURCES ${fixture}.cpp)
endforeach ()

if (TARGET eacp-graphics)
    target_sources(HostFixtureInstrument PRIVATE InstrumentEditor.cpp)
    target_link_libraries(HostFixtureInstrument PRIVATE eacp-graphics)
else ()
    target_sources(HostFixtureInstrument PRIVATE NoInstrumentEditor.cpp)
endif ()

# Plugins broken on purpose, for the validator's self-tests: each has one bug a
# validator test must catch. VST3 only, in <build>/HostFixtures/Broken, apart so
# the hosting suites' fixture folders and counts stand.
#
#   HostFixtureBrokenNaN         outputs a NaN in every block
#   HostFixtureBrokenAllocates   allocates in every process()
#   HostFixtureBrokenCrash       writes through a null pointer in process()
#   HostFixtureBrokenHang        never returns from process()
#   HostFixtureBrokenState       a load swaps two parameters' values
#   HostFixtureBrokenDiscrete    a switch that keeps a value between its steps
#                                through a load of the same step
#   HostFixtureBrokenAutomation  outputs NaN once a parameter passes 0.5
#   HostFixtureBrokenLocale      creating it changes the process's C locale
#   HostFixtureBrokenExitCrash   passes every test, then a process that
#                                prepared it crashes at exit
#
# Beside them, one that is not broken but must not be taken for it:
#
#   HostFixtureDependentState    a parameter that follows another on a load and
#                                one never persisted, which pluginval's state
#                                restoration passes
#
# The crash, exit crash and hang fixtures run only out of process, through
# MSValidator.
if (TARGET MakeASoundValidator)
    foreach (fixture BrokenNaN BrokenAllocates BrokenCrash BrokenHang BrokenState
             BrokenDiscrete BrokenAutomation BrokenLocale DependentState)
        makeasound_add_plugin(HostFixture${fixture}
                FORMATS VST3
                OUTPUT_NAME "HostFixture${fixture}"
                BUNDLE_DIRECTORY "${host_fixture_dir}/Broken"
                NO_INSTALL
                FOLDER Tests/HostFixtures
                SOURCES ${fixture}.cpp)
    endforeach ()

    # Its module pinned per platform, so the crash is at exit everywhere.
    if (WIN32)
        set(exit_crash_pin BrokenExitCrash-Windows.cpp)
    else ()
        set(exit_crash_pin BrokenExitCrash-Default.cpp)
    endif ()

    makeasound_add_plugin(HostFixtureBrokenExitCrash
            FORMATS VST3
            OUTPUT_NAME "HostFixtureBrokenExitCrash"
            BUNDLE_DIRECTORY "${host_fixture_dir}/Broken"
            NO_INSTALL
            FOLDER Tests/HostFixtures
            SOURCES BrokenExitCrash.cpp ${exit_crash_pin})

    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(HostFixtureBrokenExitCrash PRIVATE ${CMAKE_DL_LIBS})
    endif ()

    set(MAKEASOUND_HOST_FIXTURE_BROKEN_DIR "${host_fixture_dir}/Broken/VST3"
            PARENT_SCOPE)
endif ()

# A fixture that plays its automation back as audio, for the sample-accurate
# automation cases: VST3, and AU and CLAP where those formats build, in
# <build>/HostFixtures/Automation/<format>, apart so the other suites' fixture
# folders and counts stand.
#
#   HostFixtureAutomation  its left channel is parameter A's value at every
#                          sample, its right channel B's
set(automation_fixture_formats VST3)

if (TARGET MakeASoundAU)
    list(APPEND automation_fixture_formats AU)
endif ()

if (TARGET MakeASoundCLAP)
    list(APPEND automation_fixture_formats CLAP)
endif ()

makeasound_add_plugin(HostFixtureAutomation
        FORMATS ${automation_fixture_formats}
        OUTPUT_NAME "HostFixtureAutomation"
        BUNDLE_DIRECTORY "${host_fixture_dir}/Automation"
        NO_INSTALL
        FOLDER Tests/HostFixtures
        SOURCES Automation.cpp)

set(MAKEASOUND_HOST_FIXTURE_AUTOMATION_DIR "${host_fixture_dir}/Automation"
        PARENT_SCOPE)

# A fixture with factory presets, for the program cases and the validator's
# "Plugin programs": VST3, and AU and CLAP where those formats build, in
# <build>/HostFixtures/Programs/<format>, apart so the other suites' fixture
# folders and counts stand.
#
#   HostFixturePrograms  three programs, each setting its Gain
makeasound_add_plugin(HostFixturePrograms
        FORMATS ${automation_fixture_formats}
        OUTPUT_NAME "HostFixturePrograms"
        BUNDLE_DIRECTORY "${host_fixture_dir}/Programs"
        NO_INSTALL
        FOLDER Tests/HostFixtures
        SOURCES Programs.cpp)

set(MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR "${host_fixture_dir}/Programs"
        PARENT_SCOPE)

set(MAKEASOUND_HOST_FIXTURE_VST3_DIR "${host_fixture_dir}/VST3" PARENT_SCOPE)
set(MAKEASOUND_HOST_FIXTURE_AU_DIR "${host_fixture_dir}/AU" PARENT_SCOPE)

# With the CLAP format, the four fixtures are CLAP modules too, in
# <build>/HostFixtures/CLAP, beside HostFixturePair, one module holding two
# plugins, built as CLAP alone so the VST3 suites' fixture counts stand.
if (TARGET MakeASoundCLAP)
    makeasound_add_plugin(HostFixturePair
            FORMATS CLAP
            OUTPUT_NAME "HostFixturePair"
            BUNDLE_DIRECTORY "${host_fixture_dir}"
            NO_INSTALL
            FOLDER Tests/HostFixtures
            SOURCES Pair.cpp)

    set(MAKEASOUND_HOST_FIXTURE_CLAP_DIR "${host_fixture_dir}/CLAP" PARENT_SCOPE)
endif ()
