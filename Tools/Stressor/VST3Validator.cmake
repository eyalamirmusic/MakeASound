# vst3validator: Steinberg's VST 3 validator (public.sdk/samples/vst-hosting/
# validator), built as an executable of its own beside Stressor, which runs it as
# its opt-in external job reported as the test "vst3 validator" (pluginval's).
# Included only with MAKEASOUND_BUILD_VST3_VALIDATOR (off by default).
#
# The vendored SDK (ThirdParty/VST3_SDK) is trimmed to what the plugin and host
# sides need, without the validator, its test suite or the rest of the hosting
# sources, so they are fetched here, only where Stressor is built with the
# option: the vst3sdk umbrella at the vendored SDK's own tag, with its public.sdk
# submodule alone (the commit the vendored copy pins), MIT licensed like the
# rest. base, pluginterfaces and the host side the vendored targets already
# build come from vst3sdk-hosting, which this links, so the validator loads
# modules through the same loaders as MakeASoundHosting (the Windows fix in
# ThirdParty/README.md included); the umbrella's own base and pluginterfaces
# folders stay empty.
#
# An executable of its own, as pluginval builds it, rather than linked into
# Stressor: it defines main, IIDs and module globals of its own, it must not
# see Stressor's exported allocators, and a plugin that crashes it costs one
# job. Stressor finds it beside itself (STRESSOR_VST3_VALIDATOR_NAME).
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

# Steinberg's code, Steinberg's warnings, and never a unity build: the test
# suite's files repeat names in anonymous namespaces.
if (MSVC)
    target_compile_options(vst3validator PRIVATE /w)
    target_compile_options(vst3validator PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/Zc:__cplusplus>)
else ()
    target_compile_options(vst3validator PRIVATE -w)
endif ()

if (WIN32)
    target_compile_definitions(vst3validator PRIVATE NOMINMAX
            _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
endif ()

set_target_properties(vst3validator PROPERTIES
        UNITY_BUILD OFF
        FOLDER External/VST3_SDK)
