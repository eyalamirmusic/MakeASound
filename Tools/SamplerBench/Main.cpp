#include "VoiceCases.h"

#include <MakeASound/MakeASoundCore.h>

#include <cstdio>
#include <cstdlib>

int main()
{
    auto noDenormals = MakeASound::ScopedNoDenormals {};

    std::printf("Processor: %s (%s)\nCompiler: %s\nBuild type: %s\n",
                SAMPLER_BENCH_PROCESSOR,
                SAMPLER_BENCH_SYSTEM,
                SAMPLER_BENCH_COMPILER,
                SAMPLER_BENCH_BUILD_TYPE);

    SamplerBench::runVoiceCases();
    return EXIT_SUCCESS;
}
