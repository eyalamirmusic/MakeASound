set(CMAKE_FOLDER Lib/DSP)

# MakeASoundDSP: processors on the core vocabulary alone, linked only by what asks.
add_library(MakeASoundDSP STATIC
        SincResampler.cpp
        TestSynth.cpp)

target_link_libraries(MakeASoundDSP PUBLIC MakeASoundCore PRIVATE ESIMD)
makeasound_library_settings(MakeASoundDSP)
