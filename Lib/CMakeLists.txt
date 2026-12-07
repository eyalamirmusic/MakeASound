set(CMAKE_FOLDER Lib)

# MakeASoundCore: the audio and MIDI vocabulary and the processing types. No
# device backend: it includes no Devices/ header and links only Miro.
add_library(MakeASoundCore STATIC
        MakeASound/Common/Clock.cpp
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
        MakeASound/Realtime/PendingFlag.cpp)

add_library(MakeASound::Core ALIAS MakeASoundCore)

target_link_libraries(MakeASoundCore PUBLIC Miro)
target_include_directories(MakeASoundCore PUBLIC ${CMAKE_CURRENT_LIST_DIR})
makeasound_library_settings(MakeASoundCore)

if (MAKEASOUND_BUILD_DEVICES)
    include(${CMAKE_CURRENT_LIST_DIR}/Devices.cmake)
else ()
    message(STATUS "MakeASound skipped (MAKEASOUND_BUILD_DEVICES is off): core only")
endif ()

add_subdirectory(MakeASound/DSP)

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

# MSampler links eacp-core, so a core-only consumer that wants no eacp fetch
# turns MAKEASOUND_BUILD_MSAMPLER off.
if (MAKEASOUND_BUILD_MSAMPLER)
    add_subdirectory(MakeASound/MSampler)
else ()
    message(STATUS "MSampler skipped (MAKEASOUND_BUILD_MSAMPLER is off)")
endif ()
