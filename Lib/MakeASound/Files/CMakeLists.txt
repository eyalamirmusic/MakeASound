set(CMAKE_FOLDER Lib/Files)

add_library(MakeASoundFiles STATIC
        MemoryStreams.cpp
        FileStreams.cpp
        SampleConversion.cpp
        FrameReading.cpp
        FrameWriting.cpp
        WavReader.cpp
        WavWriter.cpp
        AiffReader.cpp
        AiffWriter.cpp
        AudioFileLoading.cpp)

if (WIN32)
    target_sources(MakeASoundFiles PRIVATE FileAccess-Windows.cpp)
else ()
    target_sources(MakeASoundFiles PRIVATE FileAccess-Default.cpp)
    target_compile_definitions(MakeASoundFiles PRIVATE _FILE_OFFSET_BITS=64)
endif ()

if (MAKEASOUND_BUILD_OGG_VORBIS)
    target_sources(MakeASoundFiles PRIVATE OggVorbisReader.cpp)
    target_link_libraries(MakeASoundFiles PRIVATE stb_vorbis)
endif ()

if (MAKEASOUND_BUILD_FLAC)
    target_sources(MakeASoundFiles PRIVATE
            AudioFileLoadingFlac-On.cpp
            FlacPriming.cpp
            FlacReader.cpp
            FlacWriter.cpp)
    target_link_libraries(MakeASoundFiles PRIVATE FLAC::FLAC)
else ()
    target_sources(MakeASoundFiles PRIVATE AudioFileLoadingFlac-Off.cpp)
endif ()

add_library(MakeASound::Files ALIAS MakeASoundFiles)

target_link_libraries(MakeASoundFiles PUBLIC MakeASoundCore PRIVATE ESIMD)
makeasound_library_settings(MakeASoundFiles)
