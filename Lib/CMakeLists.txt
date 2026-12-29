set(CMAKE_FOLDER MakeASound)

# MakeASoundCore: the audio and MIDI vocabulary and the processing types. No
# device backend: it includes no Devices/ header and links only Miro, eacp-core
# (FilePath, Common/FilePath.h; Realtime/MessageThreadPtr.cpp's message thread) and,
# privately, ESIMD (Audio/Buffer.cpp).
# The web's clock is one an AudioWorklet can read too (Clock-Web.cpp).
if (EMSCRIPTEN)
    set(makeasoundClock MakeASound/Common/Clock-Web.cpp)
else ()
    set(makeasoundClock MakeASound/Common/Clock.cpp)
endif ()

add_library(MakeASoundCore STATIC
        ${makeasoundClock}
        MakeASound/Audio/Buffer.cpp
        MakeASound/Audio/ParameterChanges.cpp
        MakeASound/Common/Math.cpp
        MakeASound/Audio/ProcessContext.cpp
        MakeASound/Common/ByteOrder.cpp
        MakeASound/MIDI/MidiFile.cpp
        MakeASound/MIDI/MidiInfo.cpp
        MakeASound/MIDI/MidiParser.cpp
        MakeASound/MIDI/MidiValues.cpp
        MakeASound/MIDI/MIDI.cpp
        MakeASound/Common/Text.cpp
        MakeASound/Realtime/MessageThreadPtr.cpp
        MakeASound/Realtime/PendingFlag.cpp
        MakeASound/Realtime/SampleFifo.cpp)

add_library(MakeASound::Core ALIAS MakeASoundCore)

target_link_libraries(MakeASoundCore PUBLIC Miro eacp-core PRIVATE ESIMD)
target_include_directories(MakeASoundCore PUBLIC ${CMAKE_CURRENT_LIST_DIR})
makeasound_library_settings(MakeASoundCore)

if (MAKEASOUND_BUILD_DEVICES)
    include(${CMAKE_CURRENT_LIST_DIR}/Devices.cmake)
else ()
    message(STATUS "MakeASound skipped (MAKEASOUND_BUILD_DEVICES is off): core only")
endif ()

add_subdirectory(MakeASound/DSP)
add_subdirectory(MakeASound/GPU)

if (MAKEASOUND_BUILD_PLUGIN)
    add_subdirectory(MakeASound/Plugin)
endif ()

# Beside the plugin core rather than inside it, since Plugin/Host is the plugin's
# own view of a host.
if (MAKEASOUND_BUILD_HOSTING AND NOT MAKEASOUND_DESCRIBE_BUILD)
    if (MAKEASOUND_BUILD_PLUGIN)
        add_subdirectory(MakeASound/Hosting)
    else ()
        message(STATUS "MakeASoundHosting skipped (needs MAKEASOUND_BUILD_PLUGIN)")
    endif ()
endif ()

if (MAKEASOUND_BUILD_VALIDATOR AND NOT MAKEASOUND_DESCRIBE_BUILD)
    if (TARGET MakeASoundHosting)
        add_subdirectory(MakeASound/Validator)
    else ()
        message(STATUS "MakeASoundValidator skipped (needs MakeASoundHosting)")
    endif ()
endif ()

add_subdirectory(MakeASound/Files)
add_subdirectory(MakeASound/Convolution)

if (MAKEASOUND_BUILD_MSAMPLER)
    add_subdirectory(MakeASound/MSampler)
else ()
    message(STATUS "MSampler skipped (MAKEASOUND_BUILD_MSAMPLER is off)")
endif ()

if (NOT MAKEASOUND_BUILD_SPEECH)
    message(STATUS "MakeASoundSpeech skipped (MAKEASOUND_BUILD_SPEECH is off)")
elseif (NOT TARGET MakeASound)
    message(STATUS "MakeASoundSpeech skipped (needs MAKEASOUND_BUILD_DEVICES)")
elseif (NOT MAKEASOUND_DESCRIBE_BUILD)
    add_subdirectory(MakeASound/Speech)
endif ()
