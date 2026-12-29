# ConvolutionBench: the correctness and speed of DSP::Convolver, and the speed of the
# FFT and multiplyAdd under it. Prints its tables to stdout and fails if an output is
# wrong. With --partition-lengths it compares the convolver's two partition lengths
# instead. With --two-stage it compares DSP::TwoStageConvolver over a range of tail
# block sizes with DSP::Convolver. Measure Release builds only.
cmake_host_system_information(RESULT bench_processor QUERY PROCESSOR_DESCRIPTION)
string(STRIP "${bench_processor}" bench_processor)

add_executable(ConvolutionBench
        BuildingBlocks.cpp
        ConvolutionCases.cpp
        Main.cpp
        Measurement.cpp
        Playback.cpp
        TwoStageCases.cpp)

target_link_libraries(ConvolutionBench PRIVATE MakeASoundDSP)

target_compile_definitions(ConvolutionBench PRIVATE
        CONVOLUTION_BENCH_PROCESSOR="${bench_processor}"
        CONVOLUTION_BENCH_SYSTEM="${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}"
        CONVOLUTION_BENCH_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
        CONVOLUTION_BENCH_BUILD_TYPE="$<CONFIG>")

set_makeasound_target_settings(ConvolutionBench)
