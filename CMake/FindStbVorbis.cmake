# stb_vorbis (public domain / MIT, a single C file): the Ogg Vorbis decoder behind
# Files::OggVorbisReader, fetched only with MAKEASOUND_BUILD_OGG_VORBIS. It comes
# from nothings/stb under the package name eacp uses for the same repository, at
# eacp's revision, so CPM fetches it once when eacp's Linux image codec has it
# already. Built as a static library from the implementation TU beside this file,
# with its warnings silenced; SYSTEM keeps its header's out of ours.
include(CPM)

CPMAddPackage(
        NAME stb
        GITHUB_REPOSITORY nothings/stb
        GIT_TAG 4e9b368bfc071e97206ea5c6adba68dd0cbf8897
        DOWNLOAD_ONLY YES
        DOWNLOAD_NO_PROGRESS YES
        QUIET
)

if (NOT TARGET stb_vorbis)
    add_library(stb_vorbis STATIC ${CMAKE_CURRENT_LIST_DIR}/StbVorbisImpl.c)
    target_include_directories(stb_vorbis SYSTEM PUBLIC ${stb_SOURCE_DIR})

    # Memory only: no FILE* API and no push-data API. PUBLIC, so the reader sees
    # the declarations the implementation was compiled with.
    target_compile_definitions(stb_vorbis PUBLIC
            STB_VORBIS_NO_STDIO
            STB_VORBIS_NO_PUSHDATA_API)

    set_target_properties(stb_vorbis PROPERTIES FOLDER External/stb_vorbis)
    silence_target_warnings(stb_vorbis)
endif ()
