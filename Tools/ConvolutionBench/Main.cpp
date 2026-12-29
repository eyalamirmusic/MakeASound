#include "BuildingBlocks.h"
#include "ConvolutionCases.h"
#include "TwoStageCases.h"

#include <MakeASound/MakeASoundCore.h>

#include <cstdio>
#include <cstdlib>
#include <string_view>

int main(int argc, char** argv)
{
    auto noDenormals = MakeASound::ScopedNoDenormals {};

    std::printf("Processor: %s (%s)\nCompiler: %s\nBuild type: %s\n",
                CONVOLUTION_BENCH_PROCESSOR,
                CONVOLUTION_BENCH_SYSTEM,
                CONVOLUTION_BENCH_COMPILER,
                CONVOLUTION_BENCH_BUILD_TYPE);

    ConvolutionBench::printVectorWidth();

    auto mode = argc > 1 ? std::string_view {argv[1]} : std::string_view {};

    if (mode == "--partition-lengths")
    {
        ConvolutionBench::runPartitionLengthCases();
        return EXIT_SUCCESS;
    }

    auto runCases = &ConvolutionBench::runTwoStageCases;

    if (mode != "--two-stage")
    {
        ConvolutionBench::runBuildingBlocks();
        runCases = &ConvolutionBench::runConvolutionCases;
    }

    if (!runCases())
    {
        std::fprintf(stderr, "FAILED: an output differs from direct convolution\n");
        return EXIT_FAILURE;
    }

    std::printf("\nEvery output matches direct convolution.\n");
    return EXIT_SUCCESS;
}
