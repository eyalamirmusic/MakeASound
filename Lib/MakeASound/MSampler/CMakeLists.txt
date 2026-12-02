set(CMAKE_FOLDER Lib/MSampler)

# MSampler: decoded samples and a game-style mixer (a music voice and a pool of
# one-shot voices), on the core plus MakeASoundFiles, with no device backend.
# eacp-core PRIVATE backs the reaper behind makeMessageThreadPtr(); no eacp type
# reaches a public header.
add_library(MSampler STATIC
        MessageThreadPtr.cpp
        Sample.cpp
        SampleLoading.cpp
        SampleVoice.cpp
        Mixer.cpp)

add_library(MakeASound::MSampler ALIAS MSampler)

target_link_libraries(MSampler
        PUBLIC MakeASoundCore MakeASoundFiles
        PRIVATE eacp-core)
makeasound_library_settings(MSampler)

# MSamplerPlayer: a Mixer on the default output device, a target of its own so
# MSampler stays device-free.
if (TARGET MakeASound)
    add_library(MSamplerPlayer STATIC Player.cpp)
    add_library(MakeASound::MSamplerPlayer ALIAS MSamplerPlayer)

    target_link_libraries(MSamplerPlayer
            PUBLIC MSampler MakeASound
            PRIVATE eacp-core)

    set_makeasound_target_settings(MSamplerPlayer)
else ()
    message(STATUS "MSamplerPlayer skipped (needs MAKEASOUND_BUILD_DEVICES)")
endif ()
