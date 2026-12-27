set(CMAKE_FOLDER Tools)

if (TARGET MakeASoundValidator)
    add_subdirectory(Stressor)
endif ()

if (MAKEASOUND_BUILD_CONVOLUTION_BENCH)
    add_subdirectory(ConvolutionBench)
endif ()

if (MAKEASOUND_BUILD_SAMPLER_BENCH AND TARGET MSampler)
    add_subdirectory(SamplerBench)
endif ()

if (MAKEASOUND_BUILD_FLAC AND NOT IOS AND NOT MAKEASOUND_STANDALONE_ONLY)
    add_subdirectory(IRGenerator)
else ()
    message(STATUS "IRGenerator skipped (a desktop command-line tool: needs "
            "MAKEASOUND_BUILD_FLAC, not iOS, Android or the web)")
endif ()

if (IOS)
    add_subdirectory(AUv3Probe)
endif ()
