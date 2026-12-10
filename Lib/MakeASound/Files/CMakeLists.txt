set(CMAKE_FOLDER Lib/Files)

# MakeASoundFiles: WAV and AIFF reading and writing over byte sources and sinks,
# on the core vocabulary alone, linked only by what asks.
add_library(MakeASoundFiles STATIC
        MemoryStreams.cpp
        FileStreams.cpp
        SampleConversion.cpp
        FrameReading.cpp
        FrameWriting.cpp
        WavReader.cpp
        WavWriter.cpp
        AiffReader.cpp
        AiffWriter.cpp)

# 64-bit file offsets: _fseeki64/_ftelli64 on Windows, fseeko/ftello elsewhere.
if (WIN32)
    target_sources(MakeASoundFiles PRIVATE FileAccess-Windows.cpp)
else ()
    target_sources(MakeASoundFiles PRIVATE FileAccess-Default.cpp)
    target_compile_definitions(MakeASoundFiles PRIVATE _FILE_OFFSET_BITS=64)
endif ()

# Ogg Vorbis reading over stb_vorbis, only with MAKEASOUND_BUILD_OGG_VORBIS (see
# CMake/FindStbVorbis.cmake). Off, OggVorbisReader is not built.
if (MAKEASOUND_BUILD_OGG_VORBIS)
    target_sources(MakeASoundFiles PRIVATE OggVorbisReader.cpp)
    target_link_libraries(MakeASoundFiles PRIVATE stb_vorbis)
endif ()

add_library(MakeASound::Files ALIAS MakeASoundFiles)

target_link_libraries(MakeASoundFiles PUBLIC MakeASoundCore)
makeasound_library_settings(MakeASoundFiles)
