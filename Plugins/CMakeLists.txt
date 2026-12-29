set(CMAKE_FOLDER Plugins)

add_subdirectory(Gain)
add_subdirectory(Synth)
add_subdirectory(MultiOut)

if (TARGET MakeASoundGPU AND TARGET MakeASoundPluginUI)
    add_subdirectory(Visualizer)
else ()
    message(STATUS "Visualizer skipped (needs MakeASoundGPU and MakeASoundPluginUI)")
endif ()

if (MAKEASOUND_BUILD_FLAC AND TARGET MakeASoundConvolution
        AND TARGET MakeASoundPluginUI)
    add_subdirectory(ConvolutionReverb)
else ()
    message(STATUS "ConvolutionReverb skipped (needs MAKEASOUND_BUILD_FLAC, "
            "MakeASoundConvolution and MakeASoundPluginUI)")
endif ()

# A custom standalone app needs the default one's window tier to compose, and
# this one is a desktop app: a second window and a menu bar.
if (TARGET MakeASoundStandalone AND NOT IOS AND NOT ANDROID)
    add_subdirectory(GainApp)
else ()
    message(STATUS "GainApp skipped (a desktop app: needs MakeASoundStandalone, "
            "not iOS or Android)")
endif ()
