# SamplerBench: the speed of one MSampler::SampleVoice over sample rates, channel
# layouts, fades and loop lengths. Prints its table to stdout. Measure Release builds
# only.
cmake_host_system_information(RESULT bench_processor QUERY PROCESSOR_DESCRIPTION)
string(STRIP "${bench_processor}" bench_processor)

add_executable(SamplerBench
        ../ConvolutionBench/Measurement.cpp
        Main.cpp
        VoiceCases.cpp)

target_link_libraries(SamplerBench PRIVATE MSampler)

target_compile_definitions(SamplerBench PRIVATE
        SAMPLER_BENCH_PROCESSOR="${bench_processor}"
        SAMPLER_BENCH_SYSTEM="${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}"
        SAMPLER_BENCH_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
        SAMPLER_BENCH_BUILD_TYPE="$<CONFIG>")

set_makeasound_target_settings(SamplerBench)
