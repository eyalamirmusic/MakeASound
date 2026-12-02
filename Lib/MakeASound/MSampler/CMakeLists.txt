set(CMAKE_FOLDER Lib/MSampler)

# CPM dedupes this with the device library's and the plugin core's.
find_package(eacp REQUIRED)

# MSampler: decoded samples and a game-style mixer to play them (a music voice and
# a pool of one-shot voices), on the core plus MakeASoundFiles for loading. No
# device backend: the Mixer is a Processor, run by Engine or rendered straight
# from a device callback. Nothing in the library links it.
#
# eacp-core PRIVATE: its message-thread timer, mutex and singleton back the
# reaper behind makeMessageThreadPtr() (MessageThreadPtr.cpp), and no eacp type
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

if (MAKEASOUND_UNITY_BUILD)
    set_target_properties(MSampler PROPERTIES UNITY_BUILD ON)
endif ()

set_makeasound_target_settings(MSampler)

# MSamplerPlayer: a Mixer on the default output device (Player.h), a target of
# its own so MSampler stays device-free. Only where the device library is built
# (MAKEASOUND_BUILD_DEVICES), which Lib/CMakeLists.txt includes before this
# directory; a core-only build skips it. eacp-core PRIVATE for the timer that
# polls the Engine's restart requests.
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
