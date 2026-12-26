# The plugin and its editor without describeModule(), which the tests define.
add_library(ConvolutionReverbCore STATIC
        BuiltInIRs.cpp
        ConvolutionReverbEditor.cpp
        ConvolutionReverbPanel.cpp
        ConvolutionReverbPlugin.cpp
        ParameterSlider.cpp)

target_link_libraries(ConvolutionReverbCore PUBLIC
        MakeASoundConvolution MakeASoundPluginUI)
set_target_properties(ConvolutionReverbCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
makeasound_library_settings(ConvolutionReverbCore)

res_embed_add(ConvolutionReverbCore
        FILES
        Resources/SpeakerCabinet.flac
        Resources/TightAmbience.flac
        Resources/SmallRoom.flac
        Resources/WoodenRoom.flac
        Resources/SpringTank.flac
        Resources/ReverseSwell.flac
        Resources/BrightPlate.flac
        Resources/Chamber.flac
        Resources/ConcertHall.flac
        Resources/Cathedral.flac
        NAMESPACE ConvolutionReverbResources
        CATEGORY ConvolutionReverb)

makeasound_add_plugin(ConvolutionReverb
        FORMATS Standalone VST3 AU AUv3 AAX CLAP
        OUTPUT_NAME "MakeASound Convolution Reverb"
        SOURCES ConvolutionReverbModule.cpp)

target_link_libraries(ConvolutionReverb PUBLIC ConvolutionReverbCore)
