set(CMAKE_FOLDER Lib/Speech)

# MakeASoundSpeech: speech to text, over the device library, whose DeviceManager
# opens the microphone and whose AudioSession the microphone records in. A library
# of its own, so only an app that recognizes speech links Apple's Speech
# framework, and only its Info.plist needs NSSpeechRecognitionUsageDescription.
add_library(MakeASoundSpeech STATIC
        Speech.cpp
        AudioFeed.cpp
        MicrophoneInput.cpp)

add_library(MakeASound::Speech ALIAS MakeASoundSpeech)

# SFSpeechRecognizer on iOS and macOS (Speech-Apple.mm); elsewhere every session
# ends with ErrorCode::Unsupported (Speech-Default.cpp).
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
