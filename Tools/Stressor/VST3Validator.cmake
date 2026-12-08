# StressorVST3Validator: Steinberg's VST 3 validator, linked into Stressor and run
# in a worker process (`Stressor --makeasound-vst3validator <args>`,
# Source/VST3ValidatorWorker-On.cpp) as the opt-in "vst3 validator" job, so a
# plugin that crashes it costs one job. Only with MAKEASOUND_BUILD_VST3_VALIDATOR.
# Stressor's exported operator new is inert outside an allocation check, so the
# validator may share it.
#
# The vendored SDK is trimmed of the validator and its test suite, so they are
# fetched here: the vst3sdk umbrella at the vendored SDK's tag, its public.sdk
# submodule alone. The rest comes from vst3sdk-hosting, so the validator loads
# modules through MakeASoundHosting's loaders (the Windows fix included).
#
# An OBJECT library, so every file is linked and a duplicate symbol fails the link
# instead of an archive member dropping out unseen. Left out: the SDK's main.cpp
# (main, wmain and the moduleHandle the worker defines) and the hosting self-tests
# behind -selftest, which register themselves at static initialisation.
include(CPM)

CPMAddPackage(
        NAME vst3sdk_validator
        GITHUB_REPOSITORY steinbergmedia/vst3sdk
        GIT_TAG v3.8.1_build_84
        GIT_SUBMODULES "public.sdk"
        DOWNLOAD_ONLY YES
        QUIET)

set(vst3val_sdk "${vst3sdk_validator_SOURCE_DIR}/public.sdk")
set(vst3val_source "${vst3val_sdk}/samples/vst-hosting/validator/source")
set(vst3val_suite "${vst3val_sdk}/source/vst/testsuite")

if (NOT EXISTS "${vst3val_source}/validator.cpp")
    message(FATAL_ERROR "StressorVST3Validator: no validator sources under '${vst3val_sdk}'; "
            "the vst3sdk checkout needs its public.sdk submodule")
endif ()

# The SDK's own list (samples/vst-hosting/validator/CMakeLists.txt) less what
# vst3sdk and vst3sdk-hosting already build, plus the three hosting files its
# sdk_hosting target adds that the vendored copy leaves out.
add_library(StressorVST3Validator OBJECT
        ${vst3val_source}/usediids.cpp
        ${vst3val_source}/validator.cpp
        ${vst3val_sdk}/source/vst/hosting/connectionproxy.cpp
        ${vst3val_sdk}/source/vst/hosting/plugprovider.cpp
        ${vst3val_sdk}/source/vst/hosting/processdata.cpp
        ${vst3val_sdk}/source/vst/moduleinfo/moduleinfoparser.cpp
        ${vst3val_sdk}/source/vst/utility/testing.cpp
        ${vst3val_suite}/bus/busactivation.cpp
        ${vst3val_suite}/bus/busconsistency.cpp
        ${vst3val_suite}/bus/businvalidindex.cpp
        ${vst3val_suite}/bus/checkaudiobusarrangement.cpp
        ${vst3val_suite}/bus/scanbusses.cpp
        ${vst3val_suite}/bus/sidechainarrangement.cpp
        ${vst3val_suite}/general/editorclasses.cpp
        ${vst3val_suite}/general/midilearn.cpp
        ${vst3val_suite}/general/midimapping.cpp
        ${vst3val_suite}/general/plugcompat.cpp
        ${vst3val_suite}/general/scanparameters.cpp
        ${vst3val_suite}/general/suspendresume.cpp
        ${vst3val_suite}/general/terminit.cpp
        ${vst3val_suite}/noteexpression/keyswitch.cpp
        ${vst3val_suite}/noteexpression/noteexpression.cpp
        ${vst3val_suite}/processing/automation.cpp
        ${vst3val_suite}/processing/process.cpp
        ${vst3val_suite}/processing/processcontextrequirements.cpp
        ${vst3val_suite}/processing/processformat.cpp
        ${vst3val_suite}/processing/processinputoverwriting.cpp
        ${vst3val_suite}/processing/processtail.cpp
        ${vst3val_suite}/processing/processthreaded.cpp
        ${vst3val_suite}/processing/silenceflags.cpp
        ${vst3val_suite}/processing/silenceprocessing.cpp
        ${vst3val_suite}/processing/speakerarrangement.cpp
        ${vst3val_suite}/processing/variableblocksize.cpp
        ${vst3val_suite}/state/bypasspersistence.cpp
        ${vst3val_suite}/state/invalidstatetransition.cpp
        ${vst3val_suite}/state/repeatidenticalstatetransition.cpp
        ${vst3val_suite}/state/validstatetransition.cpp
        ${vst3val_suite}/testbase.cpp
        ${vst3val_suite}/unit/checkunitstructure.cpp
        ${vst3val_suite}/unit/scanprograms.cpp
        ${vst3val_suite}/unit/scanunits.cpp
        ${vst3val_suite}/vsttestsuite.cpp)

# The vendored root first, then the fetched one for what the vendored copy lacks.
# A target's own directories precede those of what it links, so the vendored root
# is named here too, or the fetched copy of a header both hold would win. PUBLIC
# for the worker, which includes validator.h.
get_target_property(vst3val_vendored vst3sdk INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(StressorVST3Validator SYSTEM PUBLIC
        ${vst3val_vendored}
        "${vst3sdk_validator_SOURCE_DIR}"
        "${vst3val_source}")
target_link_libraries(StressorVST3Validator PUBLIC vst3sdk-hosting)

# connectionproxy.cpp checks its thread through the platform's ThreadChecker.
if (APPLE)
    target_sources(StressorVST3Validator PRIVATE
            ${vst3val_sdk}/source/common/threadchecker_mac.mm)
elseif (WIN32)
    target_sources(StressorVST3Validator PRIVATE
            ${vst3val_sdk}/source/common/threadchecker_win32.cpp)
else ()
    target_sources(StressorVST3Validator PRIVATE
            ${vst3val_sdk}/source/common/threadchecker_linux.cpp)
endif ()

# PUBLIC, so the worker sees validator.h as the library's files do.
silence_target_warnings(StressorVST3Validator)
target_compile_options(StressorVST3Validator PUBLIC
        $<$<CXX_COMPILER_ID:MSVC>:/Zc:__cplusplus>)

if (WIN32)
    target_compile_definitions(StressorVST3Validator PUBLIC NOMINMAX
            _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
endif ()

# A unity build under MAKEASOUND_UNITY_BUILD, as CI builds it. One file stays an
# object of its own: testing.cpp declares a TestBase in an anonymous namespace
# inside Steinberg::Vst, so in a batch with testbase.cpp the suite's own
# Steinberg::Vst::TestBase becomes ambiguous. The rest compile as one TU, in
# either order.
set_source_files_properties(${vst3val_sdk}/source/vst/utility/testing.cpp
        PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_target_properties(StressorVST3Validator PROPERTIES
        UNITY_BUILD ${MAKEASOUND_UNITY_BUILD}
        FOLDER External/VST3_SDK)
