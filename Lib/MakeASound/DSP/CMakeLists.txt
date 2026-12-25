set(CMAKE_FOLDER Lib/DSP)

# MakeASoundDSP: processors on the core vocabulary alone, linked only by what asks.
add_library(MakeASoundDSP STATIC
        ComplexFFT.cpp
        FFT.cpp
        FFTKernel.cpp
        SincResampler.cpp
        Spectrum.cpp
        TestSynth.cpp)

esimd_target_kernel_sources(MakeASoundDSP FFTKernelBody.cpp)

target_link_libraries(MakeASoundDSP PUBLIC MakeASoundCore PRIVATE ESIMD)
makeasound_library_settings(MakeASoundDSP)
