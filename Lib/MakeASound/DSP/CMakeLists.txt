set(CMAKE_FOLDER Lib/DSP)

# MakeASoundDSP: processors on the core vocabulary alone, linked only by what asks.
add_library(MakeASoundDSP STATIC
        TestSynth.cpp)

target_link_libraries(MakeASoundDSP PUBLIC MakeASoundCore)
makeasound_library_settings(MakeASoundDSP)
