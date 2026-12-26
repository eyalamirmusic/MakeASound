# IRGenerator: writes the synthetic impulse responses in
# Plugins/ConvolutionReverb/Resources as 48 kHz, 16-bit FLAC, into the folder it is
# given.
add_executable(IRGenerator
        Filters.cpp
        Main.cpp
        NoiseTail.cpp
        Response.cpp
        Room.cpp
        SpeakerCabinet.cpp
        SpringTank.cpp
        Swell.cpp)

target_link_libraries(IRGenerator PRIVATE MakeASoundFiles)

set_makeasound_target_settings(IRGenerator)
