set(CMAKE_FOLDER Lib/DSP)

# MakeASoundDSP: processors on the core vocabulary alone, linked only by what asks.
add_library(MakeASoundDSP STATIC
        ComplexFFT.cpp
        Convolver.cpp
        FFT.cpp
        MultiChannelConvolver.cpp
        PartitionedImpulseResponse.cpp
        SincResampler.cpp
        Spectrum.cpp
        SpectrumBank.cpp
        TestSynth.cpp
        TwoStageConvolver.cpp
        TwoStageImpulseResponse.cpp)

add_subdirectory(FFTKernel)
add_subdirectory(SincKernel)

target_link_libraries(MakeASoundDSP
        PUBLIC MakeASoundCore MakeASoundFFTKernel MakeASoundSincKernel
        PRIVATE ESIMD)
makeasound_library_settings(MakeASoundDSP)
