# vst3validator: Steinberg's VST 3 validator, an executable beside Stressor, which
# runs it as its opt-in "vst3 validator" job. Only with
# MAKEASOUND_BUILD_VST3_VALIDATOR.
#
# The vendored SDK is trimmed of the validator and its test suite, so they are
# fetched here: the vst3sdk umbrella at the vendored SDK's tag, its public.sdk
# submodule alone. The rest comes from vst3sdk-hosting, so the validator loads
# modules through MakeASoundHosting's loaders (the Windows fix included).
#
# Not linked into Stressor: it defines main, IIDs and module globals of its own,
# must not see Stressor's exported allocators, and a plugin that crashes it costs
# one job.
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
    message(FATAL_ERROR "vst3validator: no validator sources under '${vst3val_sdk}'; "
            "the vst3sdk checkout needs its public.sdk submodule")
endif ()

# The SDK's own list (samples/vst-hosting/validator/CMakeLists.txt) less what
# vst3sdk and vst3sdk-hosting already build, plus the three hosting files its
# sdk_hosting target adds that the vendored copy leaves out.
add_executable(vst3validator
        ${vst3val_source}/main.cpp
        ${vst3val_source}/usediids.cpp
        ${vst3val_source}/validator.cpp
        ${vst3val_sdk}/source/vst/hosting/connectionproxy.cpp
        ${vst3val_sdk}/source/vst/hosting/plugprovider.cpp
        ${vst3val_sdk}/source/vst/hosting/processdata.cpp
        ${vst3val_sdk}/source/vst/hosting/test/connectionproxytest.cpp
        ${vst3val_sdk}/source/vst/hosting/test/eventlisttest.cpp
        ${vst3val_sdk}/source/vst/hosting/test/hostclassestest.cpp
        ${vst3val_sdk}/source/vst/hosting/test/miditovsttest.cpp
        ${vst3val_sdk}/source/vst/hosting/test/parameterchangestest.cpp
        ${vst3val_sdk}/source/vst/hosting/test/pluginterfacesupporttest.cpp
        ${vst3val_sdk}/source/vst/hosting/test/processdatatest.cpp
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

# After the vendored root vst3sdk carries: the headers both hold are the same
# commit's, and the umbrella's base and pluginterfaces are empty.
target_include_directories(vst3validator SYSTEM AFTER PRIVATE
        "${vst3sdk_validator_SOURCE_DIR}"
        "${vst3val_source}")
target_link_libraries(vst3validator PRIVATE vst3sdk-hosting)

# connectionproxy.cpp checks its thread through the platform's ThreadChecker.
if (APPLE)
    target_sources(vst3validator PRIVATE
            ${vst3val_sdk}/source/common/threadchecker_mac.mm)
elseif (WIN32)
    target_sources(vst3validator PRIVATE
            ${vst3val_sdk}/source/common/threadchecker_win32.cpp)
else ()
    target_sources(vst3validator PRIVATE
            ${vst3val_sdk}/source/common/threadchecker_linux.cpp)
endif ()

silence_target_warnings(vst3validator)
target_compile_options(vst3validator PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/Zc:__cplusplus>)

if (WIN32)
    target_compile_definitions(vst3validator PRIVATE NOMINMAX
            _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
endif ()

# Never a unity build: the test suite's files repeat names in anonymous
# namespaces.
set_target_properties(vst3validator PROPERTIES
        UNITY_BUILD OFF
        FOLDER External/VST3_SDK)
