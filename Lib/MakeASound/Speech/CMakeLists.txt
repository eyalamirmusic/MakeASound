set(CMAKE_FOLDER Lib/Speech)

add_library(MakeASoundSpeech STATIC
        Speech.cpp
        AudioFeed.cpp
        MicrophoneInput.cpp)

add_library(MakeASound::Speech ALIAS MakeASoundSpeech)

if (APPLE)
    target_sources(MakeASoundSpeech PRIVATE Speech-Apple.mm)
    target_link_libraries(MakeASoundSpeech PRIVATE
            "-framework AVFoundation"
            "-framework Foundation"
            "-framework Speech")
else ()
    target_sources(MakeASoundSpeech PRIVATE Speech-Default.cpp)
endif ()

target_link_libraries(MakeASoundSpeech PUBLIC MakeASound)
makeasound_library_settings(MakeASoundSpeech)
