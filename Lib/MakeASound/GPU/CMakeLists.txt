set(CMAKE_FOLDER Lib/GPU)

# MakeASoundGPU: signal processing in compute shaders, with its results left in GPU
# buffers for a render pass to draw.
if (NOT TARGET eacp-gpu)
    message(STATUS "MakeASoundGPU skipped (eacp-gpu not built)")
    return()
endif ()

add_library(MakeASoundGPU STATIC GPUFFT.cpp GPUSpectrumAnalyzer.cpp)
add_library(MakeASound::GPU ALIAS MakeASoundGPU)

target_link_libraries(MakeASoundGPU PUBLIC MakeASoundDSP eacp-gpu)
makeasound_library_settings(MakeASoundGPU)
