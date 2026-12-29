# MakeASoundPluginUI: the eacp-ui pieces every format shares: the generic
# parameter editor, the resize grip, and EmbeddedEditor, the editor embedded in a
# DAW's window.
if (NOT TARGET eacp-ui)
    message(STATUS "MakeASoundPluginUI skipped (eacp-ui not built)")
    return()
endif ()

add_library(MakeASoundPluginUI STATIC
        EditorGeometry.cpp
        GenericEditor.cpp
        ResizeGrip.cpp)

# The host's units (points on Apple, pixels on Windows and X11) and where a key
# the editor left goes. None on Android, which has no format to embed in.
if (ANDROID)
elseif (WIN32)
    target_sources(MakeASoundPluginUI PRIVATE
            EmbeddedEditor.cpp EmbeddedEditor-Windows.cpp)
elseif (LINUX)
    target_sources(MakeASoundPluginUI PRIVATE
            EmbeddedEditor.cpp EmbeddedEditor-Linux.cpp)
else ()
    target_sources(MakeASoundPluginUI PRIVATE
            EmbeddedEditor.cpp EmbeddedEditor-Default.cpp)
endif ()

target_link_libraries(MakeASoundPluginUI PUBLIC
        MakeASoundPlugin eacp-ui eacp-graphics)
makeasound_library_settings(MakeASoundPluginUI)
