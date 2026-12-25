set(CMAKE_FOLDER Tools)

if (TARGET MakeASoundValidator)
    add_subdirectory(Stressor)
endif ()

if (MAKEASOUND_BUILD_CONVOLUTION_BENCH)
    add_subdirectory(ConvolutionBench)
endif ()

if (IOS)
    add_subdirectory(AUv3Probe)
endif ()
