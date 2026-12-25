set(CMAKE_FOLDER Lib/MSampler)

add_library(MSampler STATIC
        MessageThreadPtr.cpp
        Sample.cpp
        SampleLoading.cpp
        SampleVoice.cpp
        Mixer.cpp)

if (MAKEASOUND_BUILD_OGG_VORBIS)
    target_sources(MSampler PRIVATE SampleLoadingOggVorbis-On.cpp)
else ()
    target_sources(MSampler PRIVATE SampleLoadingOggVorbis-Off.cpp)
endif ()

if (MAKEASOUND_BUILD_FLAC)
    target_sources(MSampler PRIVATE SampleLoadingFlac-On.cpp)
else ()
    target_sources(MSampler PRIVATE SampleLoadingFlac-Off.cpp)
endif ()

add_library(MakeASound::MSampler ALIAS MSampler)

target_link_libraries(MSampler PUBLIC MakeASoundCore MakeASoundFiles)
makeasound_library_settings(MSampler)

if (TARGET MakeASound)
    add_library(MSamplerPlayer STATIC Player.cpp)
    add_library(MakeASound::MSamplerPlayer ALIAS MSamplerPlayer)

    target_link_libraries(MSamplerPlayer PUBLIC MSampler MakeASound)

    set_makeasound_target_settings(MSamplerPlayer)
else ()
    message(STATUS "MSamplerPlayer skipped (needs MAKEASOUND_BUILD_DEVICES)")
endif ()
